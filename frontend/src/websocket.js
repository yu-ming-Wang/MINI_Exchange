// src/websocket.js
export function connectTradeWS(onMessage) {
    const ws = new WebSocket("ws://localhost:8000/ws/trades"); // 連接 FastAPI WS
    ws.onopen = () => console.log("[WS] Connected to Trade Stream");
    ws.onmessage = (event) => {
      try {
        const trade = JSON.parse(event.data);
        onMessage(trade);
      } catch (err) {
        console.error("[WS] Invalid message:", event.data);
      }
    };
    ws.onclose = () => console.log("[WS] Disconnected");
    ws.onerror = (err) => console.error("[WS] Error:", err);
    return ws;
  }
  