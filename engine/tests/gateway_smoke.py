"""Real ZeroMQ protocol/admission/shutdown checks; writes only to a temp folder.

Run: python engine/tests/gateway_smoke.py /absolute/path/to/engine_server
Requires pyzmq and free local TCP ports 8787 and 9999.
"""
import concurrent.futures
import json
import pathlib
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

import zmq


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def run(server):
    for port in (8787, 9999):
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", port))
    context = zmq.Context()

    def connect(kind=zmq.DEALER):
        client = context.socket(kind)
        client.setsockopt(zmq.LINGER, 0)
        client.setsockopt(zmq.RCVTIMEO, 3000)
        client.setsockopt(zmq.SNDTIMEO, 3000)
        client.connect("tcp://127.0.0.1:8787")
        return client

    def request(client, message):
        client.send_string(message)
        return json.loads(client.recv_string())

    with tempfile.TemporaryDirectory(prefix="mini-exchange-smoke-") as directory:
        log_path = pathlib.Path(directory) / "server.log"
        with log_path.open("w+") as log:
            process = subprocess.Popen([server, "--no-feed"], cwd=directory, stdout=log, stderr=log)
            try:
                client = connect()
                try:
                    # ZMQ queues the request until the process has bound its socket.
                    check(request(client, "ORDER|1|AAPL|1|100|10|LIMIT")["status"] == "queued", "buy admission")
                    check(request(client, "ORDER|2|AAPL|0|99|5|LIMIT")["status"] == "queued", "sell admission")
                    for message in (
                        "ORDER|1|MSFT|1|100|1|LIMIT",  # globally duplicate ID
                        "ORDER|3|UNKNOWN|1|100|1|LIMIT",
                        "ORDER|3|AAPL|1|100.0001|1|LIMIT",  # off tick
                        "ORDER|3|AAPL|1|100|1|MARKET",
                        "ORDER|3|AAPL|2|100|1|LIMIT",
                        "ORDER|3|AAPL|1|100|-1|LIMIT",
                        "ORDER|3|AAPL|1|nan|1|LIMIT",
                    ):
                        check(request(client, message)["status"] == "error", message)
                    # Rejected requests did not consume ID 3.
                    check(request(client, "ORDER|3|AAPL|1|1|1|LIMIT")["status"] == "queued", "ID rollback")
                    for probe_id in range(100, 200):
                        snapshot = request(client, f"ORDER|{probe_id}|AAPL|1|1|1|LIMIT")
                        bids = snapshot["orderbook"]["bids"]
                        if bids and bids[0] == {"price": 100, "qty": 5}:
                            check(snapshot["best_bid"] == 100 and snapshot["best_ask"] is None, "snapshot consistency")
                            break
                        time.sleep(0.005)
                    else:
                        raise AssertionError("partial-fill depth not observed")
                    client.send_multipart([b"invalid", b"extra"])
                    check(json.loads(client.recv_string())["message"] == "bad_envelope", "multipart rejection")
                    check(request(client, "ORDER|201|AAPL|1|1|1|LIMIT")["status"] == "queued", "framing recovery")
                finally:
                    client.close()

                barrier = threading.Barrier(8)

                def duplicate_request(_):
                    peer = connect()
                    try:
                        barrier.wait(timeout=5)
                        return request(peer, "ORDER|999|AAPL|1|1|1|LIMIT")["status"]
                    finally:
                        peer.close()

                with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
                    results = list(pool.map(duplicate_request, range(8)))
                check(results.count("queued") == 1 and results.count("error") == 7, "atomic duplicate admission")

                req = connect(zmq.REQ)
                try:
                    check(request(req, "ORDER|1000|AAPL|1|1|1|LIMIT")["status"] == "queued", "REQ envelope")
                finally:
                    req.close()
                process.send_signal(signal.SIGINT)
                check(process.wait(timeout=12) == 0, "graceful shutdown")
                print("PASS gateway: decimal prices, rejection, depth, duplicate race, DEALER/REQ, framing, shutdown")
            except Exception:
                log.flush()
                log.seek(0)
                print(log.read(), file=sys.stderr)
                raise
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=5)
                context.term()


if __name__ == "__main__":
    run(str(pathlib.Path(sys.argv[1]).resolve()))
