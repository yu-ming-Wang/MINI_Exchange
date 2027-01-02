#include "portfolio_manager.hpp"
#include <iostream>
#include <fstream>
#include <algorithm>
#include "trade.hpp"

void PortfolioManager::record_trade(OrderId order_id, double pnl) {
    std::lock_guard<std::mutex> lock(mtx);
    pnl_map[order_id] += pnl;
}

void PortfolioManager::record_trade(const Trade& tr) {
    // ✅ 假設 PnL = (成交價 × 成交量)
    double pnl = tr.price.to_double() * static_cast<double>(tr.quantity);
    std::lock_guard<std::mutex> lock(mtx);
    pnl_map[tr.buy_order_id] += pnl;
    pnl_map[tr.sell_order_id] -= pnl;  // 賣方損益
}




void PortfolioManager::export_csv(const std::string& filename) const {
    std::lock_guard<std::mutex> lock(mtx);
    std::ofstream out(filename);
    out << "order_id,pnl\n";   // ✅ header
    for (const auto& [order_id, pnl] : pnl_map) {
        out << order_id << "," << pnl << "\n";
    }
}

void PortfolioManager::report() const {
    std::lock_guard<std::mutex> lock(mtx);
    std::cout << "=== Portfolio PnL ===\n";
    for (const auto& [order_id, pnl] : pnl_map) {
        std::cout << "Order " << order_id << " : " << pnl << "\n";
    }
}
