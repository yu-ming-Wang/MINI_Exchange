#pragma once
#include "order.hpp"
#include "trade.hpp"
#include <algorithm>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <unordered_set>
#include <vector>

// Single-owner book; EngineManager serializes access. add_order stages arrivals;
// match processes them in arrival order. Snapshots show processed resting orders.
class OrderBookOptimized {
public:
    using Depth = std::vector<std::pair<Price, Quantity>>;
    using BestPrices = std::pair<std::optional<Price>, std::optional<Price>>;

    explicit OrderBookOptimized(std::string sym, Price tick = Price::from_units(100))
        : symbol(std::move(sym)), tick_size(tick) {
        if (symbol.empty() || tick_size.units() == 0)
            throw std::invalid_argument("Invalid instrument configuration");
    }

    void validate_order(const Order& order) const {
        if (order.order_id == 0 || order.symbol != symbol || order.quantity <= 0)
            throw std::invalid_argument("Invalid order identity, symbol or quantity");
        if (order.side != Side::Buy && order.side != Side::Sell)
            throw std::invalid_argument("Invalid side");
        if (order.type != OrderType::LIMIT)
            throw std::invalid_argument("Only LIMIT orders are supported");
        if (order.price.units() == 0 || order.price.units() % tick_size.units() != 0)
            throw std::invalid_argument("Price must be positive and aligned to tick size");
        if (seen_ids.count(order.order_id)) throw std::invalid_argument("Duplicate order ID");
        // Book-wide capacity includes staged orders and bounds every level sum.
        if (order.quantity > std::numeric_limits<Quantity>::max() - outstanding_quantity)
            throw std::overflow_error("Book quantity capacity exceeded");
    }

    void add_order(const Order& order) {
        validate_order(order);
        const auto inserted = seen_ids.insert(order.order_id);
        try { pending.push_back(order); }
        catch (...) { seen_ids.erase(inserted.first); throw; }
        outstanding_quantity += order.quantity;
    }

    std::vector<Trade> match() {
        std::vector<Trade> trades;
        while (!pending.empty()) {
            Order incoming = pending.front();
            if (incoming.side == Side::Buy) {
                execute(incoming, sell_levels, trades);
                if (incoming.quantity) rest(incoming, buy_levels);
            } else {
                execute(incoming, buy_levels, trades);
                if (incoming.quantity) rest(incoming, sell_levels);
            }
            pending.pop_front();
        }
        return trades;
    }

    BestPrices get_best_bid_ask() const {
        BestPrices result;
        if (!buy_levels.empty()) result.first = buy_levels.begin()->first;
        if (!sell_levels.empty()) result.second = sell_levels.begin()->first;
        return result;
    }

    std::pair<Depth, Depth> get_depth(int n) const {
        if (n < 0) throw std::invalid_argument("Negative depth");
        return {depth_of(buy_levels, n), depth_of(sell_levels, n)};
    }

    std::string to_json(int depth = 5) const {
        auto [bids, asks] = get_depth(depth);
        std::ostringstream out;
        auto write = [&](const Depth& levels) {
            out << '[';
            for (std::size_t i = 0; i < levels.size(); ++i) {
                if (i) out << ',';
                out << "{\"price\":" << levels[i].first << ",\"qty\":" << levels[i].second << '}';
            }
            out << ']';
        };
        out << "{\"bids\":"; write(bids);
        out << ",\"asks\":"; write(asks);
        out << '}';
        return out.str();
    }

private:
    // Symbol, side and price belong to the book / level, not each resting order.
    struct RestingOrder { OrderId id; Quantity remaining; };
    struct PriceLevel { Quantity total = 0; std::deque<RestingOrder> orders; };

    template <typename Levels>
    void execute(Order& incoming, Levels& opposite, std::vector<Trade>& trades) {
        while (incoming.quantity > 0 && !opposite.empty()) {
            auto level = opposite.begin();
            const Price maker_price = level->first;
            if (incoming.side == Side::Buy ? incoming.price < maker_price : incoming.price > maker_price)
                break;
            auto& maker = level->second.orders.front();
            const Quantity qty = std::min(incoming.quantity, maker.remaining);
            const bool buy = incoming.side == Side::Buy;
            trades.push_back({buy ? incoming.order_id : maker.id,
                              buy ? maker.id : incoming.order_id, symbol, maker_price, qty});
            incoming.quantity -= qty;
            maker.remaining -= qty;
            level->second.total -= qty;
            outstanding_quantity -= qty;
            outstanding_quantity -= qty;
            if (maker.remaining == 0) level->second.orders.pop_front();
            if (level->second.orders.empty()) opposite.erase(level);
        }
    }

    template <typename Levels>
    static void rest(const Order& incoming, Levels& levels) {
        auto& level = levels[incoming.price];
        level.orders.push_back({incoming.order_id, incoming.quantity});
        level.total += incoming.quantity;
    }

    template <typename Levels>
    static Depth depth_of(const Levels& levels, int n) {
        Depth result;
        for (const auto& [price, level] : levels) {
            if (result.size() == static_cast<std::size_t>(n)) break;
            result.emplace_back(price, level.total);
        }
        return result;
    }

    std::string symbol;
    Price tick_size;
    Quantity outstanding_quantity = 0;
    std::deque<Order> pending;
    // IDs remain reserved for the book lifetime, including fully filled orders.
    std::unordered_set<OrderId> seen_ids;
    std::map<Price, PriceLevel, std::greater<Price>> buy_levels;
    std::map<Price, PriceLevel, std::less<Price>> sell_levels;
};
