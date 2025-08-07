import React, { useState } from "react";

const OrderForm = () => {
  const [symbol, setSymbol] = useState("AAPL");
  const [price, setPrice] = useState(195.0);
  const [qty, setQty] = useState(100);
  const [isBuy, setIsBuy] = useState(true);

  const sendOrder = async () => {
    const order = {
      order_id: Date.now(),
      symbol,
      is_buy: isBuy,
      price,
      qty
    };

    try {
      const res = await fetch("http://localhost:8000/api/order", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(order)
      });

      const data = await res.json();
      console.log("[React->FastAPI] Sent Order", data);
      alert("✅ Order Sent!");
    } catch (err) {
      console.error("❌ Failed to send order:", err);
      alert("❌ Order Failed!");
    }
  };

  return (
    <div className="w-full max-w-md mb-6 p-4 border border-gray-700 rounded-lg bg-gray-800 shadow">
      <h2 className="text-xl font-bold mb-3">📝 Place Order</h2>
      <div className="flex flex-col gap-3">
        <label className="text-sm">Symbol:</label>
        <input
          className="p-2 rounded bg-gray-900 text-white border border-gray-600"
          value={symbol}
          onChange={(e) => setSymbol(e.target.value)}
        />

        <label className="text-sm">Price:</label>
        <input
          className="p-2 rounded bg-gray-900 text-white border border-gray-600"
          type="number"
          value={price}
          onChange={(e) => setPrice(Number(e.target.value))}
        />

        <label className="text-sm">Qty:</label>
        <input
          className="p-2 rounded bg-gray-900 text-white border border-gray-600"
          type="number"
          value={qty}
          onChange={(e) => setQty(Number(e.target.value))}
        />

        <label className="text-sm">Side:</label>
        <select
          className="p-2 rounded bg-gray-900 text-white border border-gray-600"
          value={isBuy}
          onChange={(e) => setIsBuy(e.target.value === "true")}
        >
          <option value="true">Buy</option>
          <option value="false">Sell</option>
        </select>

        <button
          onClick={sendOrder}
          className="mt-3 bg-blue-500 hover:bg-blue-600 text-white py-2 px-4 rounded transition"
        >
          🚀 Send Order
        </button>
      </div>
    </div>
  );
};

export default OrderForm;
