import zmq
import json
import uuid

# ✅ 建立 ZMQ DEALER Socket
ctx = zmq.Context()
socket = ctx.socket(zmq.DEALER)
socket.identity = f"fastapi-{uuid.uuid4()}".encode()
socket.connect("tcp://127.0.0.1:8787")

# ✅ 發送訂單
def send_order(order: dict) -> dict:
    socket.setsockopt(zmq.RCVTIMEO, 1000)  # ✅ 設置 1 秒超時

    payload = f"ORDER|{order['order_id']}|{order['symbol']}|{int(order['is_buy'])}|{order['price']}|{order['qty']}|LIMIT"
    print(f"[FastAPI->ZMQ] Sending → {payload}")
    socket.send(payload.encode())

    try:
        ack = socket.recv().decode()
        print(f"[FastAPI<-ZMQ] Received ACK: {ack}")
        return json.loads(ack)
    except zmq.Again:
        print("[FastAPI<-ZMQ] Timeout: No ACK received from Gateway")
        return {"status": "error", "msg": "no ack from gateway"}
    except json.JSONDecodeError:
        print("[FastAPI<-ZMQ] Invalid ACK format")
        return {"status": "error", "msg": "invalid ack"}


# ✅ 查詢成交明細（Fills）
def query_engine_fills(order_id: int) -> dict:
    payload = f"FILLS|{order_id}"
    print(f"[FastAPI->ZMQ] Query Fills → {payload}")
    socket.send(payload.encode())

    resp = socket.recv().decode()
    print(f"[FastAPI<-ZMQ] Fills Response: {resp}")

    try:
        return json.loads(resp)
    except json.JSONDecodeError:
        return {"status": "error", "raw": resp}
