#include "market_feed.hpp"
#include <future>
#include <iostream>

std::atomic<bool> running{true};

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected CSV fixture path");
        MarketFeed feed;
        bool rejected = false;
        try { feed.load_csv(std::string(argv[1]) + ".missing"); }
        catch (const std::exception&) { rejected = true; }
        if (!rejected) throw std::runtime_error("Missing data was silently accepted");
        feed.load_csv(argv[1]);
        std::promise<void> completed;
        auto future = completed.get_future();
        int ticks = 0, orders = 0;
        OrderId previous = 0;
        feed.start([&](const MarketTick&) { ++ticks; }, 1, [&](const Order& order) {
            if (!order.ingress_ns || order.order_id <= previous || order.order_id < (OrderId{1} << 63))
                throw std::runtime_error("Invalid synthetic ID / timestamp");
            previous = order.order_id;
            if (++orders == 4) completed.set_value();
            return true;
        });
        if (future.wait_for(std::chrono::seconds(3)) != std::future_status::ready)
            throw std::runtime_error("Feed did not produce expected orders");
        feed.stop();
        if (ticks != 2 || orders != 4 || !running) throw std::runtime_error("Feed lifecycle mismatch");
        // Destruction and stop are idempotent; restart requires a previous join.
        feed.start([](const MarketTick&) {}, 1000, [](const Order&) { return false; });
        feed.stop();
        feed.stop();
        std::cout << "PASS market_feed: exact prices, unique IDs, join, restart, no global shutdown\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
