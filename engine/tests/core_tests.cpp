#include "engine_manager.hpp"
#include "order_protocol.hpp"
#include "bounded_queue.hpp"
#include <atomic>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <thread>
#include <type_traits>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(\
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + " check failed: " #expr); } while (false)

template <typename Fn> void rejects(Fn fn) {
    bool threw = false;
    try { fn(); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
}

Price price(const char* text) { return Price::from_decimal(text); }
Order order(OrderId id, Side side, const char* p, Quantity qty) {
    return Order(id, "AAPL", side, price(p), qty);
}

void test_types_and_protocol() {
    static_assert(!std::is_convertible_v<double, Price>);
    static_assert(!std::is_constructible_v<Price, double>);
    CHECK(sizeof(Quantity) == 8);
    CHECK(Order().ingress_ns == 0);
    CHECK(order(1, Side::Buy, "0.10", 1).ingress_ns == 0);
    CHECK(price("0.1") == price("0.1000"));
    CHECK(price("0.1").units() + price("0.2").units() == price("0.3").units());
    CHECK(price("150.50").to_string() == "150.5000");
    CHECK(price("922337203685477.5807").units() == std::numeric_limits<std::int64_t>::max());
    rejects([] { price("922337203685477.5808"); });
    rejects([] { price("922337203685478"); });
    for (const char* text : {"", "nan", "inf", "-1", "+1", "1e2", "1.00001", "1.", ".1", "1..0", "1x", " 1"})
        rejects([&] { price(text); });
    rejects([] { Price::from_units(-1); });
    auto parsed = parse_order_message("ORDER|123|AAPL|1|150.50|3000000000|LIMIT");
    CHECK(parsed.quantity == 3'000'000'000LL);
    CHECK(parsed.price == price("150.5"));
    CHECK(parsed.side == Side::Buy);
    CHECK(parse_integer<OrderId>("18446744073709551615") == std::numeric_limits<OrderId>::max());
    for (const char* text : {"", "-1", "1x", "18446744073709551616"})
        rejects([&] { parse_integer<OrderId>(text); });
    for (const char* msg : {
        "ORDER|1|AAPL|2|100|1|LIMIT", "ORDER|1|AAPL|1|100|1|MARKET",
        "ORDER|1|AAPL|1|100|1|WHATEVER", "ORDER|1|AAPL|1|100|1|LIMIT|",
        "ORDER|1|AAPL|1|100|1x|LIMIT", "ORDER|1|AAPL|1|nan|1|LIMIT",
        "ORDER|0|AAPL|1|100|1|LIMIT", "ORDER|-1|AAPL|1|100|1|LIMIT",
        "ORDER|1|AAPL|1|100|-1|LIMIT", "ORDER|1|AAPL|1|0|1|LIMIT",
        "ORDER|1|AAPL\"|1|100|1|LIMIT", "FILLS|1",
        "ORDER|9223372036854775808|AAPL|1|100|1|LIMIT"})
        rejects([&] { parse_order_message(msg); });
}

void test_matching() {
    OrderBookOptimized book("AAPL");
    CHECK(!book.get_best_bid_ask().first && !book.get_best_bid_ask().second);
    book.add_order(order(1, Side::Buy, "100", 10));
    book.add_order(order(2, Side::Sell, "99", 5));
    book.add_order(order(3, Side::Sell, "100", 5));
    auto fills = book.match();
    CHECK(fills.size() == 2);
    CHECK(fills[0].buy_order_id == 1 && fills[0].sell_order_id == 2);
    CHECK(fills[0].price == price("100") && fills[0].quantity == 5);
    CHECK(fills[1].quantity == 5 && fills[1].price == price("100"));
    CHECK(book.get_depth(10).first.empty() && book.get_depth(10).second.empty());
    CHECK(book.match().empty());
    rejects([&] { book.add_order(order(1, Side::Buy, "100", 1)); });

    OrderBookOptimized fifo("AAPL");
    fifo.add_order(order(10, Side::Sell, "101", 2));
    fifo.add_order(order(11, Side::Sell, "100", 3));
    fifo.add_order(order(12, Side::Sell, "100", 4));
    fifo.add_order(order(13, Side::Buy, "102", 8));
    fills = fifo.match();
    CHECK(fills.size() == 3);
    CHECK(fills[0].sell_order_id == 11 && fills[0].quantity == 3);
    CHECK(fills[1].sell_order_id == 12 && fills[1].quantity == 4);
    CHECK(fills[2].sell_order_id == 10 && fills[2].quantity == 1);
    CHECK(fills[0].price == price("100") && fills[2].price == price("101"));
    CHECK(fifo.get_depth(5).second.front().second == 1);
    CHECK(fifo.to_json() == "{\"bids\":[],\"asks\":[{\"price\":101.0000,\"qty\":1}]}");
    CHECK(fifo.get_depth(0).second.empty());
    rejects([&] { fifo.get_depth(-1); });

    // A later, better-priced buy must not jump ahead of an already-arrived sell.
    OrderBookOptimized arrival("AAPL");
    arrival.add_order(order(20, Side::Buy, "100", 1));
    arrival.add_order(order(21, Side::Sell, "99", 1));
    arrival.add_order(order(22, Side::Buy, "101", 1));
    fills = arrival.match();
    CHECK(fills.size() == 1 && fills[0].buy_order_id == 20);
    CHECK(arrival.get_best_bid_ask().first.value() == price("101"));

    // FIFO and price priority on bids, with a partially filled incoming sell.
    OrderBookOptimized bids("AAPL");
    bids.add_order(order(30, Side::Buy, "100", 3));
    bids.add_order(order(31, Side::Buy, "101", 2));
    bids.add_order(order(32, Side::Buy, "101", 1));
    bids.add_order(order(33, Side::Sell, "99", 10));
    fills = bids.match();
    CHECK(fills.size() == 3);
    CHECK(fills[0].buy_order_id == 31 && fills[1].buy_order_id == 32 && fills[2].buy_order_id == 30);
    CHECK(bids.get_depth(1).second.front().second == 4);
}

void test_validation_and_capacity() {
    OrderBookOptimized book("AAPL");
    for (Quantity q : {Quantity{0}, Quantity{-1}})
        rejects([&] { book.add_order(order(1, Side::Buy, "100", q)); });
    rejects([&] { book.add_order(order(1, Side::Buy, "0", 1)); });
    rejects([&] { book.add_order(order(1, Side::Buy, "100.0001", 1)); });
    rejects([&] { book.add_order(Order(1, "MSFT", Side::Buy, price("100"), 1)); });
    rejects([&] { book.add_order(Order(1, "AAPL", static_cast<Side>(9), price("100"), 1)); });
    rejects([&] { book.add_order(Order(1, "AAPL", Side::Buy, price("100"), 1, OrderType::MARKET)); });
    rejects([] { OrderBookOptimized invalid("AAPL", Price()); });
    OrderBookOptimized subcent("AAPL", Price::from_units(1));
    subcent.add_order(order(1, Side::Buy, "1.0001", 1));
    subcent.match();
    CHECK(subcent.get_best_bid_ask().first.value() == price("1.0001"));
    CHECK(subcent.to_json().find("1.0001") != std::string::npos);

    book.add_order(order(1, Side::Buy, "100", 3'000'000'000LL));
    book.add_order(order(2, Side::Buy, "100", 3'000'000'000LL));
    book.match();
    CHECK(book.get_depth(1).first.front().second == 6'000'000'000LL);
    OrderBookOptimized capacity("AAPL");
    capacity.add_order(order(1, Side::Buy, "100", std::numeric_limits<Quantity>::max() - 1));
    rejects([&] { capacity.add_order(order(2, Side::Buy, "100", 2)); });
    capacity.add_order(order(2, Side::Sell, "100", 1));
    CHECK(capacity.match().front().quantity == 1);
    CHECK(capacity.get_depth(1).first.front().second == std::numeric_limits<Quantity>::max() - 2);
}

// Independent reference: a flat list, selecting each best maker by scanning all
// resting orders. Used to compare batch boundaries, fill prices, FIFO and depth.
struct ReferenceBook {
    std::vector<Order> resting;
    std::vector<Trade> submit(Order incoming) {
        std::vector<Trade> fills;
        while (incoming.quantity) {
            auto best = resting.end();
            for (auto it = resting.begin(); it != resting.end(); ++it) {
                if (it->side == incoming.side) continue;
                if (incoming.side == Side::Buy ? incoming.price < it->price : incoming.price > it->price) continue;
                if (best == resting.end() ||
                    (incoming.side == Side::Buy ? it->price < best->price : it->price > best->price)) best = it;
            }
            if (best == resting.end()) break;
            const Quantity q = std::min(incoming.quantity, best->quantity);
            const bool buy = incoming.side == Side::Buy;
            fills.push_back({buy ? incoming.order_id : best->order_id,
                             buy ? best->order_id : incoming.order_id, incoming.symbol, best->price, q});
            incoming.quantity -= q;
            best->quantity -= q;
            if (!best->quantity) resting.erase(best);
        }
        if (incoming.quantity) resting.push_back(incoming);
        return fills;
    }
};

void test_random_reference() {
    for (unsigned seed : {1u, 42u, 987u}) {
        std::mt19937 generator(seed);
        OrderBookOptimized book("AAPL");
        ReferenceBook reference;
        std::vector<Trade> expected;
        for (OrderId id = 1; id <= 4000; ++id) {
            Order next(id, "AAPL", generator() % 2 ? Side::Buy : Side::Sell,
                       Price::from_units(1'000'000 + (generator() % 21) * 100), 1 + generator() % 50);
            book.add_order(next);
            auto ref_fills = reference.submit(next);
            expected.insert(expected.end(), ref_fills.begin(), ref_fills.end());
            if (id % 17 && id != 4000) continue;
            auto actual = book.match();
            CHECK(actual.size() == expected.size());
            for (std::size_t i = 0; i < actual.size(); ++i) {
                CHECK(actual[i].buy_order_id == expected[i].buy_order_id);
                CHECK(actual[i].sell_order_id == expected[i].sell_order_id);
                CHECK(actual[i].price == expected[i].price);
                CHECK(actual[i].quantity == expected[i].quantity);
                CHECK(actual[i].symbol == expected[i].symbol);
            }
            expected.clear();
            std::map<Price, Quantity, std::greater<Price>> bids;
            std::map<Price, Quantity> asks;
            for (const auto& o : reference.resting) {
                if (o.side == Side::Buy) bids[o.price] += o.quantity;
                else asks[o.price] += o.quantity;
            }
            const auto [actual_bids, actual_asks] = book.get_depth(100);
            CHECK(actual_bids == OrderBookOptimized::Depth(bids.begin(), bids.end()));
            CHECK(actual_asks == OrderBookOptimized::Depth(asks.begin(), asks.end()));
            auto best = book.get_best_bid_ask();
            CHECK(!best.first || !best.second || *best.first < *best.second);
        }
    }
}

void test_manager_admission() {
    EngineManager manager;
    manager.add_symbol("AAPL");
    manager.add_symbol("MSFT");
    auto queue = std::make_unique<OrderQueue>();
    CHECK(manager.enqueue_order(order(1, Side::Buy, "100", 10), *queue));
    rejects([&] { manager.enqueue_order(order(1, Side::Buy, "101", 1), *queue); });
    rejects([&] { manager.enqueue_order(Order(1, "MSFT", Side::Buy, price("100"), 1), *queue); });
    rejects([&] { manager.submit_order(order(1, Side::Buy, "100", 1)); });
    CHECK(manager.enqueue_order(order(2, Side::Sell, "99", 5), *queue));
    while (auto o = queue->pop()) manager.submit_queued_order(*o);
    rejects([&] { manager.submit_queued_order(order(1, Side::Buy, "100", 1)); });
    auto fills = manager.match_all();
    CHECK(fills.size() == 1 && fills.front().price == price("100"));
    CHECK(manager.get_fills_for_order(1).size() == 1);
    CHECK(manager.get_fills_for_order(2).size() == 1);
    auto snapshot = manager.get_snapshot("AAPL");
    CHECK(snapshot.best.first.value() == price("100") && !snapshot.best.second);
    CHECK(snapshot.json == "{\"bids\":[{\"price\":100.0000,\"qty\":5}],\"asks\":[]}");
    CHECK(manager.match_all().empty());
    queue->close();
    CHECK(!manager.enqueue_order(order(3, Side::Buy, "100", 1), *queue));
    // Failure did not consume the ID or quantity capacity.
    manager.submit_order(order(3, Side::Buy, "100", 1));
    rejects([&] { manager.submit_order(Order(4, "UNKNOWN", Side::Buy, price("100"), 1)); });

    EngineManager capacity;
    capacity.add_symbol("AAPL");
    auto pending = std::make_unique<OrderQueue>();
    CHECK(capacity.enqueue_order(order(1, Side::Buy, "100", std::numeric_limits<Quantity>::max() - 1), *pending));
    rejects([&] { capacity.enqueue_order(order(2, Side::Sell, "100", 2), *pending); });
    CHECK(capacity.enqueue_order(order(2, Side::Sell, "100", 1), *pending));
    while (auto o = pending->pop()) capacity.submit_queued_order(*o);
    CHECK(capacity.match_all().size() == 1);
    CHECK(capacity.enqueue_order(order(3, Side::Sell, "100", 2), *pending));

    // Full queue must roll back reservations, just like a closed queue.
    auto full = std::make_unique<OrderQueue>();
    for (std::size_t i = 0; i < OrderQueueCapacity; ++i) CHECK(full->push(Order{}));
    EngineManager rollback;
    rollback.add_symbol("AAPL");
    CHECK(!rollback.enqueue_order(order(1, Side::Buy, "100", 1), *full));
    rollback.submit_order(order(1, Side::Buy, "100", 1));
}

void test_queue() {
    BoundedQueue<int, 2> small;
    CHECK(small.empty());
    CHECK(small.push(1) && small.push(2) && small.full());
    CHECK(!small.push(3));
    CHECK(small.pop().value() == 1);
    CHECK(small.push(3));
    small.close();
    CHECK(!small.push(4));
    CHECK(small.pop().value() == 2 && small.pop().value() == 3);
    CHECK(!small.pop());

    constexpr int producers = 8, per_producer = 10'000, total = producers * per_producer;
    BoundedQueue<int, 64> queue;
    std::vector<std::atomic<int>> seen(total);
    for (auto& counter : seen) counter.store(0);
    std::atomic<int> active{producers}, consumed{0};
    std::vector<std::thread> threads;
    for (int p = 0; p < producers; ++p) threads.emplace_back([&, p] {
        for (int i = 0; i < per_producer; ++i)
            while (!queue.push(p * per_producer + i)) std::this_thread::yield();
        --active;
    });
    for (int c = 0; c < 4; ++c) threads.emplace_back([&] {
        while (active.load() || !queue.empty()) {
            if (auto value = queue.pop()) { ++seen.at(*value); ++consumed; }
            else std::this_thread::yield();
        }
    });
    for (auto& thread : threads) thread.join();
    CHECK(consumed == total);
    for (const auto& count : seen) CHECK(count == 1);
}

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests = {
        {"types_and_protocol", test_types_and_protocol}, {"matching", test_matching},
        {"validation_and_capacity", test_validation_and_capacity},
        {"random_reference", test_random_reference}, {"manager_admission", test_manager_admission},
        {"queue_mpmc", test_queue}
    };
    try {
        for (const auto& [name, run] : tests) { run(); std::cout << "PASS " << name << '\n'; }
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n'; return 1;
    }
}
