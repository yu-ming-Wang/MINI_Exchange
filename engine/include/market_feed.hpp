#pragma once
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <functional>
#include "types.hpp"
#include "order.hpp"

// We accept new market source and change to markettick pass to engine 
struct MarketTick {
    std::string symbol;
    Price open, high, low, close;
    double volume = 0;
    std::int64_t timestamp = 0;
};

class MarketFeed {
public:
    using TickHandler = std::function<void(const MarketTick&)>;
    using OrderHandler = std::function<bool(const Order&)>;
    MarketFeed();
    ~MarketFeed();
    void load_csv(const std::string& filename); 
    void start(TickHandler cb, int interval_ms, OrderHandler submit);
    void stop();

    bool enable_random_tick;  

private:
    void generate_ticks(int interval_ms);
    void emit_orders(const MarketTick& tick);
    std::thread feed_thread;
    std::atomic<bool> feed_running;
    TickHandler handler;
    OrderHandler submit_order;
    std::vector<MarketTick> bars; // 如果有資料就 replay
};
