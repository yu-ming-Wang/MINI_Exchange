#pragma once
#include <unordered_map>
#include <mutex>
#include <vector>
#include <string>
#include "trade.hpp"

class PortfolioManager {
public:
    void record_trade(OrderId order_id, double pnl);
    // ✅ 新增：支援直接傳入 Trade
    void record_trade(const Trade& tr);


    void report() const;
    void export_csv(const std::string& filename) const;


private:
    std::unordered_map<OrderId, double> pnl_map;
    mutable std::mutex mtx;
};
