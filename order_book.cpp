#include "order_book.hpp"
#include <algorithm>

std::optional<i64> OrderBook::Best_Bid_() const{
    if (bids.empty()) return std::nullopt;
    return bids.begin()->first;
}

std::optional<i64> OrderBook::Best_Ask_() const{
    if (asks.empty()) return std::nullopt;
    return asks.begin()->first;
}

u64 OrderBook::volume_at(Side side, i64 price) const{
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

                if (maker.quantity==0) 
                {
                    order_map_.erase(maker.id);
                    dq.pop_front();
                }
            }

            if (dq.empty()) asks.erase(it);
        }

        if (remaining>0){   // rest any unfilled quantity on the bid side
            bids[price].push_back(Order{id, Side::Buy, price, remaining});
            order_map_[id]= OrderLocation{side,price,(--bids[price].end())};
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

                if (maker.quantity==0) 
                {
                    order_map_.erase(maker.id);
                    dq.pop_front();
                }
            }

            if (dq.empty()) bids.erase(it);
        }

        if (remaining>0){
            asks[price].push_back(Order{id, Side::Sell, price, remaining});
            order_map_[id]=OrderLocation{side,price,(--asks[price].end())};
        }
    }
    return trades;
}

bool OrderBook::cancel(u64 order_id)
{
    auto map_it=order_map_.find(order_id);
    if(map_it==order_map_.end()) return false;

    OrderLocation order_loc=(*map_it).second;
    i64 price=order_loc.price;
    std::list<Order>::iterator it=order_loc.order_iter;

    if(order_loc.side==Side::Buy)
    {
        auto bid_it=bids.find(price);
        bid_it->second.erase(it);
        if(bid_it->second.empty()) bids.erase(bid_it); // if the price level becomes empty, erase it
    }
    else{
        auto ask_it=asks.find(price);
        ask_it->second.erase(it);
        if(ask_it->second.empty()) asks.erase(ask_it);
    }

    order_map_.erase(map_it);
    return true;
}

std::vector<Trade> OrderBook::add_market(u64 id, Side side, u64 quantity)
{
    std::vector<Trade> trades;
    if(quantity==0) return trades;
    u64 remaining = quantity;

    if(side==Side::Buy)
    {
        while(remaining>0 && !asks.empty())
        {
            auto it=asks.begin();
            auto& ls=it->second;
            i64 price = it->first;
            while(remaining>0 && !ls.empty())
            {
                auto& maker = ls.front();
                
                u64 filled = std::min(remaining,maker.quantity);
                trades.push_back(Trade{id,maker.id,price,filled,side});

                remaining-=filled;
                maker.quantity-=filled;

                if(maker.quantity==0)
                {
                    order_map_.erase(maker.id);
                    ls.pop_front();
                }
            }
            if(ls.empty()) asks.erase(it);
        }
    }
    else{
        while(remaining>0 && !bids.empty())
        {
            auto it = bids.begin();
            auto& ls = it->second;
            i64 price = it->first;

            while(remaining>0 && !ls.empty())
            {
                auto& maker = ls.front();

                u64 filled=std::min(maker.quantity,remaining);
                trades.push_back(Trade{id,maker.id,price,filled,side});

                maker.quantity-=filled;
                remaining-=filled;

                if(maker.quantity==0)
                {
                    order_map_.erase(maker.id);
                    ls.pop_front();
                }

            }
            if(ls.empty()) bids.erase(it);
        }
    }
    return trades;
}

bool OrderBook::is_crossed() const
{
    std::optional<i64> best_bid=Best_Bid_();
    std::optional<i64> best_ask=Best_Ask_();

    if(!best_bid.has_value() || !best_ask.has_value() || best_ask > best_bid) return false;
    return true;
}