#pragma once
#include "order.hpp"
#include "trade.hpp"
#include <vector>
#include <map>
#include <deque>
#include <algorithm>
#include <iomanip>

class OrderBookOptimized {
public:

    // ✅ 建構子：允許接收 symbol
    OrderBookOptimized(const std::string& sym) : symbol(sym) {}

    void add_order(const Order& o) {
        if (o.is_buy) {
            buy_levels[o.price].push_back(o);
        } else {
            sell_levels[o.price].push_back(o);
        }
    }

    std::vector<Trade> match() {
        std::vector<Trade> trades;
        // 用正向 iterator，方便在移除 price level 時不出錯
        auto buy_it = buy_levels.begin();
        auto sell_it = sell_levels.begin();

        while (buy_it != buy_levels.end() && sell_it != sell_levels.end()) {
            double buy_price = buy_it->first;
            double sell_price = sell_it->first;
            // 買價必須 >= 賣價才能撮合
            if (buy_price < sell_price) break;

            auto& buy_queue = buy_it->second;
            auto& sell_queue = sell_it->second;

            while (!buy_queue.empty() && !sell_queue.empty()) {
                Order& buy = buy_queue.front();
                Order& sell = sell_queue.front();
                int qty = std::min(buy.quantity, sell.quantity);
                trades.push_back(Trade{
                    buy.order_id, sell.order_id, buy.symbol, sell_price, qty
                });
                buy.quantity -= qty;
                sell.quantity -= qty;
                if (buy.quantity == 0) buy_queue.pop_front();
                if (sell.quantity == 0) sell_queue.pop_front();
            }

            // 清空後移除 price level，且必須小心處理 iterator 失效
            // 先記下目前 iterator
            auto old_buy = buy_it++;
            auto old_sell = sell_it++;
            if (old_buy->second.empty()) buy_levels.erase(old_buy);
            if (old_sell->second.empty()) sell_levels.erase(old_sell);
        }
        return trades;
    }

    // ✅ 取得最優 bid/ask
    std::pair<double, double> get_best_bid_ask() const {
        double best_bid = 0.0;
        double best_ask = 0.0;
        if (!buy_levels.empty()) best_bid = buy_levels.begin()->first;
        if (!sell_levels.empty()) best_ask = sell_levels.begin()->first;
        return {best_bid, best_ask};
    }    
    // ✅ 取得前 n 檔行情 (買/賣各 n 檔)
    std::pair<std::vector<std::pair<double,int>>, std::vector<std::pair<double,int>>> get_depth(int n) const {
        std::vector<std::pair<double,int>> bids;
        std::vector<std::pair<double,int>> asks;

        int count = 0;
        for (auto it = buy_levels.begin(); it != buy_levels.end() && count < n; ++it, ++count) {
            int total_qty = 0;
            for (const auto& o : it->second) total_qty += o.quantity;
            bids.push_back({it->first, total_qty});
        }

        count = 0;
        for (auto it = sell_levels.begin(); it != sell_levels.end() && count < n; ++it, ++count) {
            int total_qty = 0;
            for (const auto& o : it->second) total_qty += o.quantity;
            asks.push_back({it->first, total_qty});
        }

        return {bids, asks};
    }
    
    // ✅ 轉成 JSON（包含 n 檔深度）
    std::string to_json(int depth = 5) const {
        auto [bids, asks] = get_depth(depth);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2);
        oss << "{ \"bids\": [";
        for (size_t i = 0; i < bids.size(); ++i) {
            oss << "{\"price\":" << bids[i].first << ",\"qty\":" << bids[i].second << "}";
            if (i + 1 < bids.size()) oss << ",";
        }
        oss << "], \"asks\": [";
        for (size_t i = 0; i < asks.size(); ++i) {
            oss << "{\"price\":" << asks[i].first << ",\"qty\":" << asks[i].second << "}";
            if (i + 1 < asks.size()) oss << ",";
        }
        oss << "] }";
        return oss.str();
    }


private:
    std::string symbol;   // ✅ 需要一個成員變數存放 symbol
    std::map<double, std::deque<Order>, std::greater<double>> buy_levels;
    std::map<double, std::deque<Order>, std::less<double>> sell_levels;
};
