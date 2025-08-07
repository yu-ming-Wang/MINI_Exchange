#include "ZMQBroadcaster.hpp"
#include <sstream>
#include <iostream>

//constructor
ZMQBroadcaster::ZMQBroadcaster(const std::string& bind_url)
    : ctx(1), pub(ctx, ZMQ_PUB) {
    pub.bind(bind_url);
    std::cout << "[ZMQBroadcaster] Bound at " << bind_url << std::endl;
}

ZMQBroadcaster::~ZMQBroadcaster() {
    pub.close();
    ctx.close();
}

void ZMQBroadcaster::send(const Trade& t) {
    std::ostringstream oss;
    oss << "{"
        << "\"buy_order_id\":" << t.buy_order_id << ","
        << "\"sell_order_id\":" << t.sell_order_id << ","
        << "\"symbol\":\"" << t.symbol << "\","
        << "\"price\":" << t.price << ","
        << "\"quantity\":" << t.quantity
        << "}";
    std::string msg = oss.str();

    pub.send(zmq::buffer(msg), zmq::send_flags::none);
    std::cout << "[ZMQBroadcaster] PUB → " << msg << std::endl;
}
