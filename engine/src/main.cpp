#include "gateway.hpp"
#include "engine_manager.hpp"
#include "portfolio_manager.hpp"
#include "market_feed.hpp"
#include "latency_monitor.hpp"
#include "trade_logger.hpp"
#include "order_queue.hpp"
#include "ZMQBroadcaster.hpp"
#include "log.hpp"
//#include "KafkaBroadcaster.hpp"

#include <thread>
#include <atomic>
#include <chrono>
#include <iostream>
#include <csignal>
#include <filesystem>

OrderQueue order_queue;
std::atomic<bool> running(true);

void signal_handler(int) { running = false;}

int main(int argc, char* argv[]) {
    // 捕捉 Ctrl-C
    std::signal(SIGINT, signal_handler);

    std::filesystem::create_directories("results/latency");
    std::filesystem::create_directories("results/logs");
    std::filesystem::create_directories("results/pnl");


    bool enable_feed = true;
    if (argc > 1 && std::string(argv[1]) == "--no-feed") {
        enable_feed = false;
        std::cout << "[INFO] MarketFeed disabled (--no-feed)" << std::endl;
    }

    LatencyMonitor latency_monitor;
    EngineManager engines;
    PortfolioManager portfolio;
    TradeLogger trade_logger("results/logs/trades.csv");

    engines.set_portfolio_manager(&portfolio);
    engines.add_symbol("AAPL");
    engines.add_symbol("MSFT");
    engines.add_symbol("GOOG");

    //Open Gateway
    int port = 8787;
    Gateway gateway("tcp://*:8787", &engines, 8);

    // === Initial Broadcaster ===
    ZMQBroadcaster zmq_broadcaster("tcp://*:9999");
    //KafkaBroadcaster kafka_broadcaster("localhost:9092", "trades_topic");

    std::vector<std::unique_ptr<MarketFeed>> feeds;
    std::vector<int> feed_intervals;

    auto prepare_feed = [&](const std::string& file, int interval) {
        auto f = std::make_unique<MarketFeed>();
        f->load_csv(file);
        feeds.push_back(std::move(f));
        feed_intervals.push_back(interval);
    };

    // enable_feed = true start MarketFeed
    if (enable_feed) {
        try {
            prepare_feed("backtest_data/marketdata_AAPL_20250714_20250718.csv", 5);
            prepare_feed("backtest_data/marketdata_MSFT_20250714_20250718.csv", 15);
            prepare_feed("backtest_data/marketdata_GOOG_20250714_20250718.csv", 8);
        } catch (const std::exception& error) {
            std::cerr << "[Startup] " << error.what() << '\n';
            return 1;
        }
    }
    gateway.start();

    //matching engnine
    std::atomic<bool> matching_running{true};
    std::thread matcher([&](){
        while (matching_running || !order_queue.empty()) {
            // Bound each batch so continuous ingress cannot starve matching.
            for (std::size_t batch = 0; batch < 1024; ++batch) {
                auto order_opt = order_queue.pop();
                if (!order_opt) break;
                try { engines.submit_queued_order(*order_opt); }
                catch (const std::invalid_argument& e) {
                    std::cerr << "[REJECT] order=" << order_opt->order_id << " reason=" << e.what() << '\n';
                }
                catch (const std::overflow_error& e) {
                    std::cerr << "[REJECT] order=" << order_opt->order_id << " reason=" << e.what() << '\n';
                }
            }

            auto trades = engines.match_all(&latency_monitor);

            // for (const auto& t : trades) {
            //     trade_logger.log_trade(t);

            //     // broadcaster to all UI
            //     zmq_broadcaster.send(t);

            //     // Kafka 暫時停用
            //     // kafka_broadcaster.send(t);

            //     std::cout << "[TRADE] buy=" << t.buy_order_id
            //               << " sell=" << t.sell_order_id
            //               << " sym=" << t.symbol
            //               << " px=" << t.price
            //               << " qty=" << t.quantity << std::endl;
            // }
            std::this_thread::sleep_for(std::chrono::microseconds(10));
        }
    });

    for (std::size_t i = 0; i < feeds.size(); ++i) {
        feeds[i]->start([](const MarketTick&) {}, feed_intervals[i],
            [&](const Order& order) { return engines.enqueue_order(order, order_queue); });
    }

    // ★ 背景定時落盤執行緒（2s 一次，避免 crash 導致沒有檔案）
    std::atomic<bool> dumper_running{true};
    std::thread dumper([&]() {
         while (running && dumper_running) {
             std::this_thread::sleep_for(std::chrono::seconds(5));
             latency_monitor.export_csv("results/latency/latency.csv");
         }
         // 停機最後再確保輸出一次
         latency_monitor.export_csv("results/latency/latency.csv");
     });

    std::cout << "Exchange Engine running on tcp://localhost:" << port << std::endl;
    std::cout << "Press Ctrl-C to stop.\n";


    while (running) std::this_thread::sleep_for(std::chrono::milliseconds(100));


    // No further producers after these joins; then drain every queued order.
    gateway.stop();
    for (auto& f : feeds) f->stop();
    order_queue.close();
    matching_running = false;
    if (matcher.joinable()) matcher.join();

    // 停 dumper（會再最後落盤一次）
    dumper_running = false;
    if (dumper.joinable()) dumper.join();



    std::cout<< "Successful"<<std::endl;
    latency_monitor.export_csv("results/latency/latency.csv");
    std::cout<< "Successful"<<std::endl;
    portfolio.export_csv("results/pnl/portfolio_pnl.csv");
    std::cout<< "Successful"<<std::endl;


    std::cout << "[DONE]  Infra Matching Engine Exit.\n";
    return 0;
}
