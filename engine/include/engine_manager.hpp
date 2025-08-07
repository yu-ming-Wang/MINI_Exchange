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

class EngineManager {
public:
    void set_portfolio_manager(PortfolioManager* pm);
    //add symbol to orderbook map
    void add_symbol(const std::string& symbol);
    void submit_order(const Order& order);
    std::vector<Trade> match_all(LatencyMonitor* lm = nullptr);
    
    //call order book's function but add a mutex lock
    std::pair<double,double> get_best_bid_ask(const std::string& symbol) const;
    std::string get_orderbook_json(const std::string& symbol, int depth = 5) const;

    void record_fills(const std::vector<Trade>& trades);
    std::vector<Trade> get_fills_for_order(long long order_id);


private:
    //orderbook map for multi stock
    std::unordered_map<std::string, OrderBookOptimized> books;
    std::unordered_map<long long, std::vector<Trade>> order_fills;  //每個訂單的成交記錄
    PortfolioManager* portfolio_mgr = nullptr;
    mutable std::mutex mtx;
};
