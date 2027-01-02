#include "market_feed.hpp"
#include "order.hpp"
#include <fstream>
#include <sstream>
#include <chrono>
#include <iostream>
#include <random>
#include <cmath>

extern std::atomic<bool> running;

namespace {
// Reserved namespace for built-in synthetic orders; network IDs use lower half.
std::atomic<OrderId> synthetic_id{OrderId{1} << 63};
}

MarketFeed::MarketFeed() : enable_random_tick(false), feed_running(false) {}
MarketFeed::~MarketFeed() { stop(); }

void MarketFeed::load_csv(const std::string& filename) {
    if (feed_thread.joinable()) throw std::logic_error("Stop feed before loading data");
    std::ifstream input(filename);
    if (!input) throw std::runtime_error("Cannot open market data: " + filename);
    std::vector<MarketTick> loaded;
    std::string line;
    std::getline(input, line);
    while (std::getline(input, line)) {
        std::istringstream row(line);
        MarketTick tick;
        std::string field;
        std::getline(row, field, ','); tick.timestamp = parse_integer<std::int64_t>(field);
        std::getline(row, tick.symbol, ',');
        std::getline(row, field, ','); tick.open = Price::from_decimal(field);
        std::getline(row, field, ','); tick.high = Price::from_decimal(field);
        std::getline(row, field, ','); tick.low = Price::from_decimal(field);
        std::getline(row, field, ','); tick.close = Price::from_decimal(field);
        std::getline(row, field);
        if (!field.empty() && field.back() == '\r') field.pop_back();
        std::size_t consumed = 0;
        tick.volume = std::stod(field, &consumed);
        if (consumed != field.size() || !std::isfinite(tick.volume) || tick.volume < 0 ||
            tick.timestamp < 0 || tick.symbol.empty() || tick.open.units() == 0 ||
            tick.low.units() == 0 || tick.high < tick.low || tick.open < tick.low ||
            tick.open > tick.high || tick.close < tick.low || tick.close > tick.high)
            throw std::invalid_argument("Invalid market bar in " + filename);
        loaded.push_back(tick);
    }
    bars = std::move(loaded);
}

void MarketFeed::start(TickHandler cb, int interval_ms, OrderHandler submit) {
    if (feed_thread.joinable()) throw std::logic_error("Feed already started; call stop first");
    if (!cb || !submit || interval_ms < 0) throw std::invalid_argument("Invalid feed configuration");
    handler = std::move(cb);
    submit_order = std::move(submit);
    feed_running = true;
    feed_thread = std::thread(&MarketFeed::generate_ticks, this, interval_ms);
}

void MarketFeed::stop() {
    feed_running = false;
    if (feed_thread.joinable()) feed_thread.join();
}

void MarketFeed::emit_orders(const MarketTick& tick) {
    // Synthetic demonstration only; not a bar-based strategy fill model.
    for (Side side : {Side::Buy, Side::Sell}) {
        Order order(synthetic_id.fetch_add(1), tick.symbol, side,
                    side == Side::Buy ? tick.open : tick.close, 100);
        order.ingress_ns = static_cast<TimestampNs>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
        while (running && feed_running && !submit_order(order)) {
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
    }
}

void MarketFeed::generate_ticks(int interval_ms) {
    try {
        if (!bars.empty()) {
            for (const auto& tick : bars) {
                if (!running || !feed_running) break;
                handler(tick);
                emit_orders(tick);
                for (int elapsed = 0; elapsed < interval_ms && running && feed_running; ++elapsed)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        } else if (enable_random_tick) {
            std::mt19937 generator(42);
            while (running && feed_running) {
                MarketTick tick;
                tick.symbol = "AAPL";
                const auto units = 1'000'000 + static_cast<std::int64_t>(generator() % 1000) * 100;
                tick.open = tick.close = Price::from_units(units);
                tick.high = Price::from_units(units + 100);
                tick.low = Price::from_units(units - 100);
                tick.volume = 1000;
                tick.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                handler(tick);
                emit_orders(tick);
                for (int elapsed = 0; elapsed < interval_ms && running && feed_running; ++elapsed)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "[MarketFeed] " << error.what() << '\n';
    }
    // Exhausting one source must not shut down all other feeds / the gateway.
    feed_running = false;
}
