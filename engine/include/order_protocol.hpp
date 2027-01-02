#pragma once
#include "order.hpp"
#include <vector>

// Existing external text protocol: decimal currency price, not raw price units.
inline Order parse_order_message(const std::string& data) {
    std::vector<std::string_view> fields;
    std::string_view view(data);
    std::size_t start = 0;
    for (;;) {
        const auto end = view.find('|', start);
        fields.push_back(view.substr(start, end == view.npos ? view.npos : end - start));
        if (end == view.npos) break;
        start = end + 1;
    }
    if (fields.size() != 7 || fields[0] != "ORDER")
        throw std::invalid_argument("Invalid order message");
    if (fields[2].empty() || fields[2].size() > 32)
        throw std::invalid_argument("Invalid symbol");
    for (char c : fields[2])
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-'))
            throw std::invalid_argument("Invalid symbol");
    if (fields[3] != "0" && fields[3] != "1") throw std::invalid_argument("Invalid side");
    if (fields[6] != "LIMIT") throw std::invalid_argument("Only LIMIT orders are supported");
    Order order(parse_integer<OrderId>(fields[1]), std::string(fields[2]),
                fields[3] == "1" ? Side::Buy : Side::Sell,
                Price::from_decimal(fields[4]), parse_integer<Quantity>(fields[5]));
    if (!order.order_id || order.order_id >= (OrderId{1} << 63) || order.quantity <= 0 || !order.price.units())
        throw std::invalid_argument("Invalid order ID, price or quantity");
    return order;
}
