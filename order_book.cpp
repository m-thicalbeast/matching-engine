#include "order_book.hpp"
#include <algorithm>

std::optional<i64> OrderBook::best_bid(){
    if (bids.empty()) return std::nullopt;
    return bids.begin()->first;
}

std::optional<i64> OrderBook::best_ask(){
    if (asks.empty()) return std::nullopt;
    return asks.begin()->first;
}

u64 OrderBook::volume_at(Side side, i64 price){
    u64 total= 0;

    if (side== Side::Buy){
        auto it= bids.find(price);  // look up the exact queried price on the bid side
        if (it!= bids.end()){
            for (auto& order: it->second){
                total+=(order.quantity);
            }
        }
    }
    else{
        auto it= asks.find(price);
        if (it!= asks.end()){
            for (auto& order: it->second){
                total+=(order.quantity);
            }
        }
    }

    return total;
}

std::vector<Trade> OrderBook::add_limit(u64 id, Side side, i64 price, u64 quantity){
    std::vector<Trade> trades;
    if (quantity==0) return trades;
    u64 remaining= quantity;

    if (side== Side::Buy){
        // match against the lowest asks while ask price <= aggressor buy price
        while (remaining>0 && !asks.empty()){
            auto it= asks.begin();
            i64 ask_price= it->first;

            if (ask_price > price) break;

            auto& dq= it->second;   // The deque of the orders at the ask price
            while (remaining>0 && !dq.empty()){
                Order& maker= dq.front();
                u64 filled= std::min(remaining, maker.quantity);

                trades.push_back(Trade{id, maker.id, ask_price, filled, side});

                remaining-= filled;
                maker.quantity-= filled;

                if (maker.quantity==0) dq.pop_front();
            }

            if (dq.empty()) asks.erase(it);
        }

        if (remaining>0){   // rest any unfilled quantity on the bid side
            bids[price].push_back(Order{id, Side::Buy, price, remaining});
        }
    }
    else{
        while (remaining>0 && !bids.empty()){
            auto it= bids.begin();
            i64 bid_price= it->first;

            if (bid_price < price) break;

            auto& dq= it->second;
            while (remaining>0 && !dq.empty()){
                Order& maker= dq.front();
                u64 filled= std::min(remaining, maker.quantity);

                trades.push_back(Trade{id, maker.id, bid_price, filled, side});

                remaining-= filled;
                maker.quantity-= filled;

                if (maker.quantity==0) dq.pop_front();
            }

            if (dq.empty()) bids.erase(it);
        }

        if (remaining>0){
            asks[price].push_back(Order{id, Side::Sell, price, remaining});
        }
    }

    return trades;
}