#include "gateway.hpp"
#include "lockfree_ringbuffer.hpp"
#include <iostream>
#include <sstream>
#include <vector>

extern LockFreeRingBuffer<Order, 65536> order_queue;

Gateway::Gateway(const std::string& bind_addr, EngineManager* em, int num_workers)
    : ctx(1), frontend(ctx, ZMQ_ROUTER), engine_mgr(em), running(false), worker_count(num_workers)
{
    // ✅ ROUTER frontend binds TCP for external clients
    frontend.bind(bind_addr);
}

Order Gateway::parse_order(const std::string& data) {
    std::stringstream ss(data);
    std::string token;
    std::vector<std::string> fields;
    while (std::getline(ss, token, '|')) fields.push_back(token);
    if (fields.size() < 7) throw std::runtime_error("Invalid order format");

    return Order(std::stoll(fields[1]), fields[2], std::stoi(fields[3]) != 0,
                 std::stod(fields[4]), std::stoi(fields[5]),
                 (fields[6] == "LIMIT") ? OrderType::LIMIT : OrderType::MARKET);
}

void Gateway::start() {
    running = true;

    // ✅ Backend DEALER endpoint for workers (internal transport)
    std::thread(&Gateway::frontend_loop, this).detach();

    // ✅ Launch worker threads
    for (int i = 0; i < worker_count; i++) {
        workers.emplace_back(&Gateway::worker_loop, this);
    }
}

void Gateway::stop() {
    running = false;
    frontend.close();      // ✅ 主動關閉 ROUTER socket
    ctx.close();           // ✅ 關閉 ZMQ context，釋放 inproc 地址
    for (auto& w : workers) {
        if (w.joinable()) w.join();
    }
}

// ✅ ROUTER Frontend Thread: binds tcp:// and connects to backend DEALER
void Gateway::frontend_loop() {
    zmq::socket_t backend(ctx, ZMQ_DEALER);
    backend.bind("inproc://yuming_slaves");   // ✅ Workers will connect here

    // ✅ ZeroMQ Proxy: handles Client <-> Worker routing automatically
    zmq::proxy(frontend, backend);
}

void Gateway::worker_loop() {
    zmq::socket_t worker(ctx, ZMQ_DEALER);
    worker.connect("inproc://yuming_slaves");

    while (running) {
        try {
            zmq::message_t identity;
            zmq::message_t payload;

            // ✅ 接收第一個 frame (identity)
            if (!worker.recv(identity, zmq::recv_flags::none)) continue;

            // ✅ 嘗試接收第二個 frame (payload)
            auto res = worker.recv(payload, zmq::recv_flags::dontwait);
            bool has_payload = res.has_value();

            if (!has_payload) {
                payload.copy(identity);   // payload = identity
                identity.rebuild();       // 清空 identity
            }

            std::string data(static_cast<char*>(payload.data()), payload.size());
            std::cerr << "[Worker] Raw data received: [" << data << "]\n";

            // ✅ 確認協議是否 ORDER|
            if (data.rfind("ORDER|", 0) != 0) {
                std::cerr << "[Worker] Ignored non-order payload\n";
                continue;
            }

            // ✅ 解析訂單
            Order order;
            try {
                order = parse_order(data);

                // ✅ 推入訂單隊列
                while (!order_queue.push(order)) {
                    std::this_thread::sleep_for(std::chrono::microseconds(10));
                }
            } catch (const std::exception& e) {
                std::cerr << "[Worker] parse failed: " << e.what() << " | raw=" << data << "\n";

                // 🔴 回錯誤 JSON 給 FastAPI
                if (identity.size() > 0) worker.send(identity, zmq::send_flags::sndmore);
                std::ostringstream err;
                err << "{\"status\":\"error\",\"message\":\"" << e.what() << "\"}";
                worker.send(zmq::buffer(err.str()), zmq::send_flags::none);
                continue;
            }

            // ✅ 取 OrderBook Snapshot（防止例外）
            double best_bid = 0, best_ask = 0;
            std::string orderbook_json = "[]";
            try {
                std::tie(best_bid, best_ask) = engine_mgr->get_best_bid_ask(order.symbol);
                orderbook_json = engine_mgr->get_orderbook_json(order.symbol, 5);
            } catch (...) {
                std::cerr << "[Worker] Failed to fetch orderbook snapshot\n";
            }

            // ✅ 構造 ACK JSON
            std::ostringstream oss;
            oss << "{"
                << "\"status\":\"accepted\","
                << "\"order_id\":" << order.order_id << ","
                << "\"symbol\":\"" << order.symbol << "\","
                << "\"best_bid\":" << best_bid << ","
                << "\"best_ask\":" << best_ask << ","
                << "\"orderbook\":" << orderbook_json
                << "}";

            // ✅ 立即回覆 FastAPI，不等撮合
            if (identity.size() > 0) worker.send(identity, zmq::send_flags::sndmore);
            worker.send(zmq::buffer(oss.str()), zmq::send_flags::none);

            std::cerr << "[Worker] ACK sent to FastAPI: " << oss.str() << "\n";
        }
        catch (const std::exception& e) {
            std::cerr << "[Worker] Fatal exception: " << e.what() << "\n";
        }
        catch (...) {
            std::cerr << "[Worker] Unknown fatal exception!\n";
        }
    }
}


