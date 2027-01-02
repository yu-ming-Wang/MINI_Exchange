#include <iostream>
#include <chrono>
#include "orderbook_optimized.hpp"
#include "latency_monitor.hpp"
#include "order.hpp"


// g++ benchmark_latency_match.cpp latency_monitor.cpp -o benchmark -I ../include


int main() {
    OrderBookOptimized book("TEST");
    LatencyMonitor lm;

    int total_orders = 1000000;
    // Each timed sell has one resting counterparty. Include staging + matching.
    // IDs are globally unique for this book's lifetime.
    for (int i = 0; i < total_orders; ++i) {
        const OrderId id = static_cast<OrderId>(i) * 2 + 1;
        book.add_order(Order(id, "TEST", Side::Buy, Price::from_decimal("100"), 1));
        book.match();
        Order sell_order(id + 1, "TEST", Side::Sell, Price::from_decimal("99"), 1);

        auto t0 = std::chrono::steady_clock::now();
        book.add_order(sell_order);
        auto trades = book.match();
        auto t1 = std::chrono::steady_clock::now();
        if (trades.size() != 1 || trades.front().quantity != 1) return 1;

        long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        lm.record(ns);
    }

    lm.export_csv("match_latency.csv");

    std::cout << "Benchmark completed. Latencies saved to match_latency.csv\n";

    std::cout << "=== Core Matching Algo Latency Report ===" << std::endl;
    std::cout << "Total orders: " << total_orders << std::endl;
    std::cout << "Average: " << lm.average() << " ns" << std::endl;
    std::cout << "Median: " << lm.median() << " ns" << std::endl;
    std::cout << "p90: " << lm.p(90) << " ns" << std::endl;
    std::cout << "p99: " << lm.p(99) << " ns" << std::endl;

    return 0;
}
