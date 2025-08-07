import React, { useEffect, useState } from "react";

const RecentTrades = () => {
  const [trades, setTrades] = useState([]);

  useEffect(() => {
    const ws = new WebSocket("ws://localhost:8000/ws/trades");

    ws.onopen = () => console.log("[WS] ✅ Connected to /ws/trades");
    ws.onerror = (err) => console.error("[WS] ❌ Error:", err);
    ws.onclose = () => console.log("[WS] 🔌 Disconnected");

    ws.onmessage = (event) => {
      console.log("[WS] 📥 Received:", event.data); // ✅ Debug print raw msg
      try {
        const trade = JSON.parse(event.data); // 解析 JSON
        console.log("[WS] ✅ Parsed Trade:", trade);
        setTrades((prev) => [trade, ...prev.slice(0, 30)]); // 更新列表
      } catch (err) {
        console.error("[WS] ❌ Invalid Trade JSON:", event.data);
      }
    };

    return () => ws.close();
  }, []);

  return (
    <div className="w-full max-w-3xl bg-gray-800 rounded-lg shadow-lg p-4 mt-6">
      <h3 className="text-xl font-bold mb-3">📈 Recent Trades</h3>
      <div className="overflow-x-auto">
        <table className="w-full border-collapse">
          <thead className="bg-gray-700 text-gray-300">
            <tr>
              <th className="p-2">Buy ID</th>
              <th className="p-2">Sell ID</th>
              <th className="p-2">Symbol</th>
              <th className="p-2">Price</th>
              <th className="p-2">Qty</th>
            </tr>
          </thead>
          <tbody>
            {trades.map((t, i) => (
              <tr
                key={i}
                className={`border-b border-gray-700 transition duration-300 ${
                  t.buy_order_id ? "text-green-400" : "text-red-400"
                }`}
              >
                <td className="p-2">{t.buy_order_id}</td>
                <td className="p-2">{t.sell_order_id}</td>
                <td className="p-2">{t.symbol}</td>
                <td className="p-2">{t.price}</td>
                <td className="p-2">{t.quantity}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </div>
  );
};

export default RecentTrades;
