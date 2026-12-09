#pragma once    // to prevent re- definition

#include <cstdint>
#include <vector>
#include <optional>
#include <map>
#include <deque>

using i64= int64_t;
using u64= uint64_t;

enum class Side{
    Buy, Sell
};

class Order{
    public:
        u64 id= 0;
        Side side= Side::Buy;
        i64 price= 0;
        u64 quantity= 0;
};

class Trade{
    public:
        u64 taker_orderid= 0;
        u64 maker_orderid= 0;
        i64 price= 0;
        u64 quantity= 0;
        Side agressor_side= Side::Buy;
};

class OrderBook{
    public:
        // matches against the opposite side and rests the remaining quantity in FIFO order
        std::vector<Trade> add_limit(u64 id, Side side, i64 price, u64 quantity);

        std::optional<i64> best_bid();
        std::optional<i64> best_ask();
        u64 volume_at(Side side, i64 price);    // orders resting at that price level on the opposite side

    private:
        std::map<i64, std::deque<Order>, std::greater<i64>> bids;   // highest bid first
        std::map<i64, std::deque<Order>> asks;  // lowest ask first
};