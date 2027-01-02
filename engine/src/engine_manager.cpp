#include "engine_manager.hpp"
#include "trade.hpp"
#include <iostream>
#include <chrono>

void EngineManager::set_portfolio_manager(PortfolioManager* pm) {
    std::lock_guard<std::mutex> lock(mtx);
    portfolio_mgr = pm;
}

void EngineManager::add_symbol(const std::string& symbol, Price tick) {
    std::lock_guard<std::mutex> lock(mtx);
    if (books.find(symbol) == books.end()) {
        books.emplace(symbol, OrderBookOptimized(symbol, tick));
        admitted_quantity.emplace(symbol, 0);
        std::cerr << "[EngineManager] Added symbol: " << symbol << std::endl;
    }
}

void EngineManager::validate_order(const Order& order) const {
    std::lock_guard<std::mutex> lock(mtx);
    validate_order_locked(order);
}

void EngineManager::validate_order_locked(const Order& order) const {
    auto it = books.find(order.symbol);
    if (it == books.end()) throw std::invalid_argument("Unknown symbol");
    if (order_ingress_ns.count(order.order_id)) throw std::invalid_argument("Duplicate order ID");
    it->second.validate_order(order);
    if (order.quantity > std::numeric_limits<Quantity>::max() - admitted_quantity.at(order.symbol))
        throw std::overflow_error("Instrument quantity capacity exceeded");
}

void EngineManager::submit_order(const Order& order) {
    std::lock_guard<std::mutex> lock(mtx);
    validate_order_locked(order);

    const auto inserted = order_ingress_ns.emplace(order.order_id, order.ingress_ns);
    if (!inserted.second) throw std::invalid_argument("Duplicate order ID");
    try { books.at(order.symbol).add_order(order); }
    catch (...) { order_ingress_ns.erase(inserted.first); throw; }
    admitted_quantity.at(order.symbol) += order.quantity;
}

bool EngineManager::enqueue_order(const Order& order, OrderQueue& queue) {
    std::lock_guard<std::mutex> lock(mtx);
    validate_order_locked(order);
    queued_orders.emplace(order.order_id, order);
    try {
        order_ingress_ns.emplace(order.order_id, order.ingress_ns);
        if (!queue.push(order)) {
            queued_orders.erase(order.order_id);
            order_ingress_ns.erase(order.order_id);
            return false;
        }
    } catch (...) {
        queued_orders.erase(order.order_id);
        order_ingress_ns.erase(order.order_id);
        throw;
    }
    admitted_quantity.at(order.symbol) += order.quantity;
    return true;
}

void EngineManager::submit_queued_order(const Order& notification) {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = queued_orders.find(notification.order_id);
    if (it == queued_orders.end()) throw std::invalid_argument("Order was not queued or was already processed");
    // Process the admission-owned copy, not mutable fields from the notification.
    books.at(it->second.symbol).add_order(it->second);
    queued_orders.erase(it);
}

std::vector<Trade> EngineManager::match_all(LatencyMonitor* lm) {
    std::lock_guard<std::mutex> lock(mtx);
    std::vector<Trade> all_trades;

    for (auto& [symbol, book] : books) {

        auto trades = book.match();

        // Gateway parse -> fill, including resting time; NOT client E2E latency.
        if (lm && !trades.empty()) {
            const uint64_t match_ns = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());

            for (const auto& tr : trades) {
                if (auto itB = order_ingress_ns.find(tr.buy_order_id); itB != order_ingress_ns.end() && itB->second && match_ns >= itB->second) {
                    lm->record(static_cast<long>(match_ns - itB->second));
                }
                if (auto itS = order_ingress_ns.find(tr.sell_order_id); itS != order_ingress_ns.end() && itS->second && match_ns >= itS->second) {
                    lm->record(static_cast<long>(match_ns - itS->second));
                }
            }
        }

        // 記錄成交
        for (const auto& t : trades) {
            admitted_quantity.at(symbol) -= t.quantity;
            admitted_quantity.at(symbol) -= t.quantity;
            order_fills[t.buy_order_id].push_back(t);
            order_fills[t.sell_order_id].push_back(t);
        }

        // update PnL
        if (portfolio_mgr) {
            for (const auto& tr : trades) {
                portfolio_mgr->record_trade(tr);
            }
        }

        all_trades.insert(all_trades.end(), trades.begin(), trades.end());
    }

    return all_trades;
}

OrderBookOptimized::BestPrices EngineManager::get_best_bid_ask(const std::string& symbol) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = books.find(symbol);
    if (it == books.end()) {
        throw std::invalid_argument("Unknown symbol");
    }
    return it->second.get_best_bid_ask();
}

std::string EngineManager::get_orderbook_json(const std::string& symbol, int depth) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = books.find(symbol);
    if (it == books.end()) {
        throw std::invalid_argument("Unknown symbol");
    }
    return it->second.to_json(depth);
}

EngineManager::Snapshot EngineManager::get_snapshot(const std::string& symbol, int depth) const {
    std::lock_guard<std::mutex> lock(mtx);
    const auto& book = books.at(symbol);
    return {book.get_best_bid_ask(), book.to_json(depth)};
}

std::vector<Trade> EngineManager::get_fills_for_order(OrderId order_id) {
    std::lock_guard<std::mutex> lock(mtx);
    if (order_fills.find(order_id) == order_fills.end()) {
        return {};
    }
    return order_fills[order_id];
}
