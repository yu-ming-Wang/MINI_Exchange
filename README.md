```
測試 fastapi 和我的engnie 和 client url的互動
Terminal 1:
uvicorn app.main:app --reload --port 8000

Terminal 2:
./engine_main --no-feed


Terminal 3:
curl -X POST http://127.0.0.1:8000/order      
     -H "Content-Type: application/json"      
     -d '{"order_id":1,"symbol":"AAPL","is_buy":true,"price":150.5,"qty":10}'

```


```
Client (curl/React)  -->  FastAPI HTTP (port 8000)
                                │
                                ▼
                     ZeroMQ (tcp://127.0.0.1:8787)
                                │
                                ▼
                     C++ Engine Gateway (撮合引擎)
```



```
                    🔹 Order Path (Ultra Low Latency) 🔹
Trader (FastAPI DEALER) 
        │
        ▼
 ZeroMQ (ROUTER/DEALER)
        │
        ▼
 Matching Engine (C++ Worker)
        │
        └───✅ ACK → ZeroMQ → FastAPI → Trader


                    🔹 Market Data Path (Broadcast) 🔹
Matching Engine (C++) 
        │  (每次撮合 / OrderBook 變動時)
        ▼
 Kafka Producer (libkafka C++)
        │
        ▼
Kafka Cluster (Topics)
   ├── trades_topic
   └── orderbook_topic
        │
 ┌──────┴───────────────────────┐
 │                              │
 ▼                              ▼
Front-end (React WebSocket)   Risk/Analytics (Python, Spark, etc.)



```





```
[C++ Engine] --HTTP POST /api/trade--> [FastAPI WS Server] --broadcast--> [React UI]

C++ Engine 每成交一筆 → send_trade_json() → HTTP POST JSON → FastAPI

FastAPI 透過 /api/trade → 廣播 JSON 給所有 /ws/trades WebSocket 客戶端

React UI (frontend) 透過 WebSocket → 即時更新表格


---

React 透過 @app.websocket → 訂閱即時交易。

C++ Engine 透過 @app.post → 推送成交給後端。

Debug 透過 @app.get → 查詢目前連線情況。

React UI 下單
   ↓ (HTTP POST /api/order)
FastAPI (zmq_client.send_order)
   ↓ (ZMQ)
Gateway (ROUTER/DEALER)
   → ✅ 立刻回 ACK {"status":"accepted"}  (不論是否撮合)
   → 撮合 → C++ Engine → send_trade_json() → FastAPI /api/trade → WS → UI 更新
✅ 最後資料流
React UI 送單

FastAPI /api/order 透過 ZMQ → Gateway

Gateway 立刻回 "status": "accepted"（不管有沒有撮合）

FastAPI 回傳給 UI → UI 顯示「Order Accepted」

如果之後撮合成功 → Engine 透過 /api/trade 推送成交 → WebSocket → UI 更新

```
```

                      ┌────────────────────────────┐
                      │        React UI (Web)      │
                      │  - WebSocket 交易推送       │
                      │  - REST API 下單            │
                      └────────────┬───────────────┘
                                   │
                      REST /ws     │  WebSocket
                    (FastAPI)      │  (Trade Broadcast)
                                   │
           ┌───────────────────────┴──────────────────────┐
           │               FastAPI WS Gateway             │
           │  /api/order  → ROUTER/DEALER → Engine        │
           │  /ws/trades  ← SUB ← PUB (Engine)            │
           │  /api/trade  (HTTP Fallback, 可選)           │
           └───────────────────────┬──────────────────────┘
                                   │
     ROUTER/DEALER (下單 ACK)      │        PUB/SUB (Trade Event)
┌──────────────────────────────────┴─────────────────────────────────┐
│                      Matching Engine (C++)                        │
│   - 處理下單 (via Gateway ROUTER/DEALER)                          │
│   - 撮合產生多筆 Trade                                            │
│   - 廣播成交 JSON (ZeroMQ PUB)                                    │
│   - 同步 Produce Trade JSON → Kafka                               │
└───────────────────────────┬──────────────────────────────────────┘
                            │
                Kafka Producer (C++ librdkafka)
                            │
          ┌─────────────────┴─────────────────┐
          │                                   │
  Risk / PnL 系統 (Consumer)         Data Lake / Backtest (Consumer)

```


```
frontend/
 └─ src/
     ├─ components/
     │    ├─ OrderForm.jsx       ✅ 下單表單 (Tailwind)
     │    └─ RecentTrades.jsx    ✅ Trade Board (Tailwind)
     ├─ App.jsx                  ✅ 只負責組合元件
     └─ index.css                ✅ 只保留 @import "tailwindcss";
```

```
psql -U jonathan -d exchange -h 127.0.0.1
sudo -u postgres psql exchange

search database instruction

SELECT * FROM market_data ORDER BY ts DESC LIMIT 10;
CREATE INDEX idx_market_data_ts ON market_data(ts DESC);

```