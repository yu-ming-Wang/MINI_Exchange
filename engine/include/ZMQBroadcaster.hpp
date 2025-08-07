#pragma once
#include <zmq.hpp>
#include "trade.hpp"

class ZMQBroadcaster {
public:
    explicit ZMQBroadcaster(const std::string& bind_url);
    ~ZMQBroadcaster();

    void send(const Trade& t);

private:
    zmq::context_t ctx;
    zmq::socket_t pub;
};
