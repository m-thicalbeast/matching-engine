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

bool OrderBook::has_sufficient_liquidity(u64 user_id,Side side, i64 limit_price, u64 quantity, STPPolicy stp) const{
    u64 available= 0;

    if (side== Side::Buy){
        for (auto& [ask_price, orders]: asks){
            if (ask_price> limit_price) break;
            for (auto& order: orders){
                if(order.userId==user_id)
                {
                    if(stp!=STPPolicy::CancelResting) return false;
                    continue;
                }
                available+= order.quantity;
                if (available>= quantity) return true;
            }
        }
    }
    else{
        for (auto& [bid_price, orders]: bids){
            if (bid_price< limit_price) break;
            for (auto& order: orders){
                if(order.userId==user_id)
                {
                    if(stp!=STPPolicy::CancelResting) return false;
                    continue;
                }
                available+= order.quantity;
                if (available>= quantity) return true;
            }
        }
    }
    return false;
}

std::vector<Trade> OrderBook::add_limit(u64 user_id,u64 id, Side side, i64 price, u64 quantity, TimeinForce tif,STPPolicy stp_policy){
    std::vector<Trade> trades;
    if (quantity==0) return trades;

    if (tif== TimeinForce::FOK && !(has_sufficient_liquidity(user_id,side, price, quantity,stp_policy))) return trades;

    u64 remaining= quantity;

    if (side== Side::Buy){
        // match against the lowest asks while ask price <= aggressor buy price
        while (remaining>0 && !asks.empty())
        {
            auto it= asks.begin();
            i64 ask_price= it->first;

            if (ask_price > price) break;

            auto& dq= it->second;   // The deque of the orders at the ask price
            while (remaining>0 && !dq.empty()){
                Order& maker= dq.front();
                if(user_id==maker.userId)
                {
                    HandleSTP(remaining,dq,stp_policy);
                    continue;
                }
                u64 filled= std::min(remaining, maker.quantity);

                trades.push_back(Trade{user_id,maker.userId, id, maker.OrderId, ask_price, filled, side});

                remaining-= filled;
                maker.quantity-= filled;

                if (maker.quantity==0) 
                {
                    order_map_.erase(maker.OrderId);
                    dq.pop_front();
                }
            }

            if (dq.empty()) asks.erase(it);
        }

        if (remaining>0 && tif== TimeinForce::GTC){   // rest any unfilled quantity on the bid side
            bids[price].push_back(Order{user_id,id,Side::Buy, price, remaining,stp_policy});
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
                if(user_id==maker.userId)
                {
                    HandleSTP(remaining,dq,stp_policy);
                    continue;
                }

                u64 filled= std::min(remaining, maker.quantity);
                trades.push_back(Trade{user_id,maker.userId,id, maker.OrderId, bid_price, filled, side});

                remaining-= filled;
                maker.quantity-= filled;

                if (maker.quantity==0) 
                {
                    order_map_.erase(maker.OrderId);
                    dq.pop_front();
                }
            }

            if (dq.empty()) bids.erase(it);
        }

        if (remaining>0 && tif== TimeinForce::GTC){
            asks[price].push_back(Order{user_id,id, Side::Sell, price, remaining,stp_policy});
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
        if(bid_it->second.empty()) bids.erase(bid_it);  // if the price level becomes empty, erase it
    }
    else{
        auto ask_it=asks.find(price);
        ask_it->second.erase(it);
        if(ask_it->second.empty()) asks.erase(ask_it);
    }

    order_map_.erase(map_it);
    return true;
}

std::vector<Trade> OrderBook::add_market(u64 user_id,u64 id, Side side, u64 quantity,STPPolicy stp_policy)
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
                if(user_id==maker.userId)
                {
                    HandleSTP(remaining,ls,stp_policy);
                    continue;
                }
                u64 filled = std::min(remaining,maker.quantity);
                trades.push_back(Trade{user_id,maker.userId,id,maker.OrderId,price,filled,side});

                remaining-=filled;
                maker.quantity-=filled;

                if(maker.quantity==0)
                {
                    order_map_.erase(maker.OrderId);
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
                if(user_id==maker.userId)
                {
                    HandleSTP(remaining,ls,stp_policy);
                    continue;
                }
                u64 filled=std::min(maker.quantity,remaining);
                trades.push_back(Trade{user_id,maker.userId,id,maker.OrderId,price,filled,side});

                maker.quantity-=filled;
                remaining-=filled;

                if(maker.quantity==0)
                {
                    order_map_.erase(maker.OrderId );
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

bool OrderBook::modify(u64 user_id,u64 order_id,i64 new_price,i64 new_qty)
{
    if(new_qty<0) return false;
    auto map_it = order_map_.find(order_id);
    if(map_it==order_map_.end()) return false; // if order_id doesnot exist, we return false
    
    OrderLocation& ord_loc=map_it->second;
    std::list<Order>:: iterator ord_it = ord_loc.order_iter;
    if(ord_it->userId!=user_id)
    {
        return false;// cant allow a different user to change order of another user.
    }
    if(new_qty==0) return cancel(order_id); // new_qty==0 is same as cancelling the order
    Side side = ord_loc.side;
    i64 old_price = ord_loc.price;
    STPPolicy stp=ord_it->stp;
    if(old_price==new_price && ord_it->quantity >= static_cast<u64>(new_qty)) // FIFO sustained only if new qty is less than equal to old one,
    {
        ord_it->quantity=new_qty; // if you increase the volume, you get pushed back
        return true;
    }

    cancel(order_id);
    add_limit(user_id,order_id,side,new_price,new_qty,TimeinForce::GTC,stp);
    return true;
}   

void OrderBook::HandleSTP(u64& remaining, std::list<Order>& ls, STPPolicy stp_policy)
{
    Order& maker= ls.front();
    switch (stp_policy)
    {
    case STPPolicy::CancelResting:
        order_map_.erase(maker.OrderId);
        ls.pop_front();
        break;

    case STPPolicy::CancelIncoming:
        remaining = 0;
        break;

    case STPPolicy::CancelBoth:
        remaining = 0;
        order_map_.erase(maker.OrderId);
        ls.pop_front();
        break;

    case STPPolicy::DecrementCancel:
        if (maker.quantity > remaining)
        {
            maker.quantity -= remaining;
            remaining = 0;     
        }
        else if (maker.quantity < remaining)
        {
            remaining -= maker.quantity;
            order_map_.erase(maker.OrderId);
            ls.pop_front();
        }
        else
        {
            order_map_.erase(maker.OrderId);
            ls.pop_front();
            remaining = 0;
        }
    }
}