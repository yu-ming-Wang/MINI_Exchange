import requests
import time
import random
import statistics
import pandas as pd

URL = "http://localhost:8000/api/order"

symbols = ["AAPL", "MSFT", "GOOG"]
latencies = []

for i in range(1000):
    order = {
        "order_id": int(time.time() * 1e6) + i,
        "symbol": random.choice(symbols),
        "is_buy": bool(random.getrandbits(1)),
        "price": round(150 + random.random() * 5, 2),
        "qty": random.choice([10, 20, 50, 100])
    }

    t0 = time.perf_counter_ns()
    res = requests.post(URL, json=order)
    t1 = time.perf_counter_ns()

    latency_us = (t1 - t0) / 1000
    latencies.append(latency_us)

    if i % 100 == 0:
        print(f"[{i}] ACK={res.status_code} | Latency={latency_us:.2f} µs")

# 統計報告
print("\n=== Order Latency Report ===")
print(f"Total orders: {len(latencies)}")
print(f"Average: {statistics.mean(latencies):.2f} µs")
print(f"Median: {statistics.median(latencies):.2f} µs")
print(f"p90: {statistics.quantiles(latencies, n=10)[8]:.2f} µs")
print(f"p99: {sorted(latencies)[int(0.99 * len(latencies))]:.2f} µs")

# 輸出到 CSV
pd.DataFrame(latencies, columns=["latency_us"]).to_csv("client_rest_latency.csv", index=False)
