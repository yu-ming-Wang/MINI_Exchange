#pragma once
#include <string>
#include "types.hpp"

struct Trade {
    OrderId buy_order_id;
    OrderId sell_order_id;
    std::string symbol;
    Price price;
    Quantity quantity;
};
