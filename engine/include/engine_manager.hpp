#pragma once
#include <unordered_map>
#include <string>
#include <mutex>
#include "orderbook_optimized.hpp"
#include "latency_monitor.hpp"
#include "order.hpp"
#include "trade.hpp"
#include "portfolio_manager.hpp"
#include "trade_logger.hpp"
#include "order_queue.hpp"
#include <cstdint>

class EngineManager {
public:
    void set_portfolio_manager(PortfolioManager* pm);
    //add symbol to orderbook map
    void add_symbol(const std::string& symbol, Price tick = Price::from_units(100));
    void validate_order(const Order& order) const;
    void submit_order(const Order& order);
    // Admission reserves IDs and quantity atomically with a nonblocking enqueue.
    // false means queue full / closed and leaves no reservation behind.
    bool enqueue_order(const Order& order, OrderQueue& queue);
    void submit_queued_order(const Order& notification);
    std::vector<Trade> match_all(LatencyMonitor* lm = nullptr);
    
    //call order book's function but add a mutex lock
    OrderBookOptimized::BestPrices get_best_bid_ask(const std::string& symbol) const;
    std::string get_orderbook_json(const std::string& symbol, int depth = 5) const;
    struct Snapshot { OrderBookOptimized::BestPrices best; std::string json; };
    Snapshot get_snapshot(const std::string& symbol, int depth = 5) const;

    std::vector<Trade> get_fills_for_order(OrderId order_id);


private:
    void validate_order_locked(const Order& order) const;
    //orderbook map for multi stock
    std::unordered_map<std::string, OrderBookOptimized> books;
    std::unordered_map<OrderId, std::vector<Trade>> order_fills;
    std::unordered_map<OrderId, TimestampNs> order_ingress_ns;
    std::unordered_map<OrderId, Order> queued_orders;
    std::unordered_map<std::string, Quantity> admitted_quantity;
    PortfolioManager* portfolio_mgr = nullptr;
    mutable std::mutex mtx;
};
