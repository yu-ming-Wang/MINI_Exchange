import OrderForm from "./components/OrderForm.jsx";
import RecentTrades from "./components/RecentTrades.jsx";

function App() {
  return (
    <div className="relative min-h-screen text-black p-6 overflow-hidden">
      {/* ✅ 雙層波浪背景 */}
      <div className="wave-bg-1"></div>
      <div className="wave-bg-2"></div>

      {/* ✅ UI 內容 */}
      <h1 className="text-3xl font-bold mb-6 relative z-10">Mini Exchange Dashboard</h1>
      <OrderForm />
      <RecentTrades />
    </div>
  );
}

export default App;
