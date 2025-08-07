from fastapi import FastAPI, WebSocket, WebSocketDisconnect, Request
from fastapi.responses import JSONResponse
from fastapi.middleware.cors import CORSMiddleware
import asyncio
import json
import zmq
import zmq.asyncio
import sys, os

sys.path.append(os.path.dirname(__file__))
import zmq_client   

app = FastAPI(title="Mini Exchange WS API", version="1.0")

# ✅ 允許 React UI 跨域
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],  
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)

clients = set()  # ✅ 用 set 代替 list，避免重複與刪除問題

# ================================
# 🔹 WebSocket：UI 訂閱交易資料
# ================================
@app.websocket("/ws/trades")
async def trades_ws(websocket: WebSocket):
    await websocket.accept()
    clients.add(websocket)
    print(f"[WS] Client connected, total={len(clients)}")
    try:
        while True:
            await asyncio.sleep(10)  # ✅ 不阻塞，保持連線心跳
    except WebSocketDisconnect:
        clients.remove(websocket)
        print(f"[WS] Client disconnected, total={len(clients)}")

# ================================
# 🔹 ZeroMQ SUB → 廣播到所有 WS Client
# ================================
ctx = zmq.asyncio.Context()
trade_sub = ctx.socket(zmq.SUB)    #use a sub socket to listen zmq broacast
trade_sub.connect("tcp://127.0.0.1:9999")   # ✅ 與 ZMQBroadcaster 相同 port
trade_sub.subscribe("")

async def zmq_listener():
    print("[ZMQ→WS] Listener started on tcp://127.0.0.1:9999")
    while True:
        msg = await trade_sub.recv_string()
        print(f"[ZMQ→WS] Received from Engine: {msg}")
        # ✅ 廣播到所有客戶端
        for ws in list(clients):  # copy 避免 RuntimeError
            try:
                await ws.send_text(msg)
            except:
                clients.remove(ws)

# ✅ 啟動背景任務
@app.on_event("startup")
async def startup_event():
    asyncio.create_task(zmq_listener())

# ================================
# 🔹 REST API: React UI 下單 → ZMQ Gateway
# ================================
@app.post("/api/order")
async def send_order(request: Request):
    order = await request.json()
    ack = zmq_client.send_order(order)
    print(f"[API] Order forwarded to Gateway → ACK: {ack}")
    return {"status": "sent", "ack": ack, "order": order}

# 測試 API
@app.get("/api/clients")
async def get_clients():
    return {"connected_clients": len(clients)}

if __name__ == "__main__":
    import uvicorn
    uvicorn.run(app, host="0.0.0.0", port=8000)
