#include "gateway.hpp"
#include "order_queue.hpp"
#include "order_protocol.hpp"
#include <iostream>
#include <sstream>
#include <chrono>
#include <vector>
#include "log.hpp"

extern OrderQueue order_queue;

Gateway::Gateway(const std::string& bind_addr, EngineManager* em, int num_workers)
    : ctx(8), frontend(ctx, ZMQ_ROUTER), engine_mgr(em), running(false), worker_count(num_workers)
{
    // ✅ ROUTER frontend binds TCP for external clients
    frontend.bind(bind_addr);
}

Order Gateway::parse_order(const std::string& data) {
    return parse_order_message(data);
}

void Gateway::start() {
    running = true;
    frontend.set(zmq::sockopt::linger, 0); // 0 = close socket immediately

    //NEW ADD
    backend = std::make_unique<zmq::socket_t>(ctx, ZMQ_DEALER);
    backend->set(zmq::sockopt::linger, 0);
    backend->bind("inproc://yuming_slaves");

    proxy_thread = std::thread([this]{
        try {
            zmq::proxy(frontend, *backend);
        } catch (const zmq::error_t& e) {
            // 關閉流程時常見: ETERM / ENOTSOCK；此時忽略即可
            std::cerr << "[Proxy] exit: " << e.what() << "\n";
        } catch (...) {
            std::cerr << "[Proxy] unknown exception on exit\n";
        }
    });

    // ✅ Launch worker threads
    for (int i = 0; i < worker_count; i++) {
        workers.emplace_back(&Gateway::worker_loop, this);
    }
}

void Gateway::stop() {
    running = false;
    // Shutdown is context-thread-safe. Do not close sockets while proxy uses them.
    try { ctx.shutdown(); } catch (...) {}

    // 現在 join 不會卡
    for (auto& w : workers) if (w.joinable()) w.join();
    if (proxy_thread.joinable()) proxy_thread.join();
    if (backend) { try { backend->close(); } catch (...) {} }
    try { frontend.close(); } catch (...) {}
    try { ctx.close(); } catch (...) {}
}


void Gateway::worker_loop() try {
    zmq::socket_t worker(ctx, ZMQ_DEALER);
    worker.set(zmq::sockopt::linger, 0);
    worker.set(zmq::sockopt::rcvtimeo, 100);
    worker.connect("inproc://yuming_slaves");

    while (running) {
        try {
            zmq::message_t identity;
            if (!worker.recv(identity, zmq::recv_flags::none)) continue;
            std::vector<std::string> frames;
            while (worker.get(zmq::sockopt::rcvmore)) {
                zmq::message_t frame;
                if (!worker.recv(frame, zmq::recv_flags::none))
                    throw std::runtime_error("Incomplete multipart message");
                frames.emplace_back(static_cast<char*>(frame.data()), frame.size());
            }
            const bool req = !frames.empty() && frames.front().empty();
            auto reply = [&](const std::string& message) {
                worker.send(identity, zmq::send_flags::sndmore);
                if (req) worker.send(zmq::buffer("", 0), zmq::send_flags::sndmore);
                worker.send(zmq::buffer(message), zmq::send_flags::none);
            };
            if (!((frames.size() == 1 && !req) || (frames.size() == 2 && req))) {
                reply(R"({"status":"error","message":"bad_envelope"})");
                continue;
            }

            Order order;
            try {
                order = parse_order(frames.back());
                order.ingress_ns = static_cast<TimestampNs>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
                while (!engine_mgr->enqueue_order(order, order_queue)) {
                    if (!running || order_queue.closed()) throw std::runtime_error("Gateway stopping");
                    std::this_thread::sleep_for(std::chrono::microseconds(50));
                }
            } catch (const std::exception& error) {
                std::cerr << "[Worker] Order rejected: " << error.what() << '\n';
                reply(R"({"status":"error","message":"bad_order"})");
                continue;
            }

            // One lock for both best prices and depth. This snapshot may precede
            // processing of the queued order; queued is not a fill confirmation.
            auto snapshot = engine_mgr->get_snapshot(order.symbol, 5);
            std::ostringstream out;
            out << "{\"status\":\"queued\",\"order_id\":" << order.order_id
                << ",\"symbol\":\"" << order.symbol << "\",\"best_bid\":"
                << (snapshot.best.first ? snapshot.best.first->to_string() : "null")
                << ",\"best_ask\":"
                << (snapshot.best.second ? snapshot.best.second->to_string() : "null")
                << ",\"orderbook\":" << snapshot.json << '}';
            reply(out.str());
        } catch (const zmq::error_t& error) {
            if (!running) break;
            std::cerr << "[Worker] ZMQ error: " << error.what() << '\n';
        }
    }
} catch (const zmq::error_t& error) {
    // Shutdown may precede connection of a newly launched worker.
    if (running) std::cerr << "[Worker] startup error: " << error.what() << '\n';
}
