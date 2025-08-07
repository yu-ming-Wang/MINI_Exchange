#pragma once
#include <string>
#include "trade.hpp"

class KafkaBroadcaster {
public:
    KafkaBroadcaster(const std::string& brokers, const std::string& topic);
    ~KafkaBroadcaster();

    void send(const Trade& t);

private:
    struct Impl;
    Impl* impl;
};
