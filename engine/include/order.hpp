#pragma once
#include <string>
#include "types.hpp"
#include <utility>

struct Order {
    OrderId order_id = 0;
    std::string symbol;
    Side side = Side::Buy;
    Price price;
    Quantity quantity = 0;
    OrderType type = OrderType::LIMIT;

    // order進入系統（gateway/worker parse 完，推入 queue 前）的時間戳（ns）
    TimestampNs ingress_ns = 0;

    // Default Constructor (for RingBuffer internal array)
    Order() = default;

    // Parameterized Constructor
    Order(OrderId id, std::string sym, Side direction, Price p, Quantity qty,
          OrderType t = OrderType::LIMIT)
        : order_id(id), symbol(std::move(sym)), side(direction), price(p), quantity(qty), type(t) {}
};
