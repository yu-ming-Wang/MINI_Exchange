#pragma once
#include <string>

struct Trade {
    long long buy_order_id;
    long long sell_order_id;
    std::string symbol;
    double price;
    int quantity;
};
