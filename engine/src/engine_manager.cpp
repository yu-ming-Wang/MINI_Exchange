#include "engine_manager.hpp"
#include "trade.hpp"
#include <iostream>

void EngineManager::set_portfolio_manager(PortfolioManager* pm) {
    portfolio_mgr = pm;
}

void EngineManager::add_symbol(const std::string& symbol) {
    std::lock_guard<std::mutex> lock(mtx);
    if (books.find(symbol) == books.end()) {
        books.emplace(symbol, OrderBookOptimized(symbol));
        std::cerr << "[EngineManager] Added symbol: " << symbol << std::endl;
    }
}

void EngineManager::submit_order(const Order& order) {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = books.find(order.symbol);
    if (it == books.end()) {
        std::cerr << "[EngineManager] Unknown symbol: " << order.symbol << std::endl;
        return;
    }
    it->second.add_order(order);
}

std::vector<Trade> EngineManager::match_all(LatencyMonitor* lm) {
    std::lock_guard<std::mutex> lock(mtx);
    std::vector<Trade> all_trades;

    for (auto& [symbol, book] : books) {
        auto t0 = std::chrono::high_resolution_clock::now();
        auto trades = book.match();
        auto t1 = std::chrono::high_resolution_clock::now();

        if (lm) {
            long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
            lm->record(ns);
        }

        // ✅ 記錄成交
        record_fills(trades);

        // ✅ 更新 PnL
        if (portfolio_mgr) {
            for (const auto& tr : trades) {
                portfolio_mgr->record_trade(tr);
            }
        }

        all_trades.insert(all_trades.end(), trades.begin(), trades.end());
    }

    return all_trades;
}

std::pair<double, double> EngineManager::get_best_bid_ask(const std::string& symbol) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = books.find(symbol);
    if (it == books.end()) {
        return {0.0, 0.0};
    }
    return it->second.get_best_bid_ask();
}

std::string EngineManager::get_orderbook_json(const std::string& symbol, int depth) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = books.find(symbol);
    if (it == books.end()) {
        return "[]";
    }
    return it->second.to_json(depth);
}

void EngineManager::record_fills(const std::vector<Trade>& trades) {
    for (const auto& t : trades) {
        order_fills[t.buy_order_id].push_back(t);
        order_fills[t.sell_order_id].push_back(t);
    }
}

std::vector<Trade> EngineManager::get_fills_for_order(long long order_id) {
    std::lock_guard<std::mutex> lock(mtx);
    if (order_fills.find(order_id) == order_fills.end()) {
        return {};
    }
    return order_fills[order_id];
}
