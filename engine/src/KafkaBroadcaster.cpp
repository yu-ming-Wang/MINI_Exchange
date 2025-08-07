#include "KafkaBroadcaster.hpp"
#include <librdkafka/rdkafka.h>
#include <sstream>
#include <iostream>

struct KafkaBroadcaster::Impl {
    rd_kafka_t* rk;
    rd_kafka_topic_t* rkt;
    rd_kafka_conf_t* conf;
    std::string topic;
};

KafkaBroadcaster::KafkaBroadcaster(const std::string& brokers, const std::string& topic) {
    impl = new Impl();
    impl->topic = topic;

    char errstr[512];
    impl->conf = rd_kafka_conf_new();
    if (rd_kafka_conf_set(impl->conf, "bootstrap.servers", brokers.c_str(), errstr, sizeof(errstr)) != RD_KAFKA_CONF_OK) {
        throw std::runtime_error(std::string("Kafka conf error: ") + errstr);
    }
    impl->rk = rd_kafka_new(RD_KAFKA_PRODUCER, impl->conf, errstr, sizeof(errstr));
    if (!impl->rk) throw std::runtime_error(std::string("Failed to create Kafka producer: ") + errstr);
    impl->rkt = rd_kafka_topic_new(impl->rk, topic.c_str(), nullptr);
    std::cout << "[KafkaBroadcaster] Connected to " << brokers << " topic=" << topic << std::endl;
}

KafkaBroadcaster::~KafkaBroadcaster() {
    rd_kafka_flush(impl->rk, 5000);
    rd_kafka_topic_destroy(impl->rkt);
    rd_kafka_destroy(impl->rk);
    delete impl;
}

void KafkaBroadcaster::send(const Trade& t) {
    std::ostringstream oss;
    oss << "{"
        << "\"buy_order_id\":" << t.buy_order_id << ","
        << "\"sell_order_id\":" << t.sell_order_id << ","
        << "\"symbol\":\"" << t.symbol << "\","
        << "\"price\":" << t.price << ","
        << "\"quantity\":" << t.quantity
        << "}";
    std::string msg = oss.str();

    rd_kafka_produce(impl->rkt, RD_KAFKA_PARTITION_UA, RD_KAFKA_MSG_F_COPY,
                     (void*)msg.c_str(), msg.size(), nullptr, 0, nullptr);
    rd_kafka_poll(impl->rk, 0);
    std::cout << "[KafkaBroadcaster] Sent → " << msg << std::endl;
}
