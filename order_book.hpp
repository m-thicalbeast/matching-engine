#pragma once    // to prevent re- definition

#include <cstdint>
#include <vector>
#include <optional>
#include <map>
#include <unordered_map>
#include <list>

using i64= int64_t;
using u64= uint64_t;

enum class Side{
    Buy, Sell
};

enum class TimeinForce{
    GTC, IOC, FOK
};

enum class STPPolicy{
    CancelResting, CancelIncoming,
    CancelBoth, DecrementCancel
};

enum class EventType{
    Trade, BookDelta
};

enum class DeltaAction{
    Add, Modify, Remove, Fill
};

class Order{
    public:
        u64 userId=0;
        u64 orderId= 0;
        Side side= Side::Buy;
        i64 price= 0;
        u64 quantity= 0;
        STPPolicy stp=STPPolicy::CancelResting;
};

class Trade{
    public:
        u64 taker_userID=0;
        u64 maker_userID=0;
        u64 taker_orderid= 0;
        u64 maker_orderid= 0;
        i64 price= 0;
        u64 quantity= 0;
        Side aggressor_side= Side::Buy;
};

class BookDelta{
    public:
        u64 seq_num= 0;
        i64 price= 0;
        u64 orderId= 0;
        u64 quantity_delta= 0;
        u64 remaining_quantity= 0;
        DeltaAction action= DeltaAction::Add;
        Side side= Side::Buy;
};

class EngineEvent{
    public:
        u64 seq_num= 0;
        EventType type= EventType::BookDelta;
        Trade trade{};
        BookDelta delta{};
};

class OrderLocation{
    public:
        Side side=Side::Buy;
        i64 price=0;
        std::list<Order>::iterator order_iter;
};

class OrderBook{
    public:
        // matches against the opposite side and rests the remaining quantity in FIFO order
        std::vector<Trade> add_limit(u64 user_id,u64 id, Side side, i64 price, u64 quantity, TimeinForce tif,STPPolicy stp_policy);
        std::vector<Trade> add_market(u64 user_id,u64 id,Side side,u64 quantity,STPPolicy stp_policy); //executes market order, unfilled quantity is dropped
        bool cancel(u64 order_id); // returns true if found and erased, false otherwise
        bool modify(u64 user_id,u64 order_id,i64 new_price,u64 new_qty);
        
        bool is_crossed() const; // checks if the market is crossed, that is , if best_bid >=best_ask
        std::optional<i64> Best_Bid_() const;
        std::optional<i64> Best_Ask_() const;
        u64 volume_at(Side side, i64 price) const;    // orders resting at that price level on the opposite side

        const std::vector<EngineEvent>& events() const{return events_;}     // read- only peek into the event log   
        std::vector<EngineEvent> take_events();     // transferring control of the event log to the caller
        u64 last_seq_num() const{return next_seq -1;}   // sequence number of the most recently emitted event 

    private:
        std::map<i64, std::list<Order>, std::greater<i64>> bids;   // highest bid first
        std::map<i64, std::list<Order>> asks;  // lowest ask first
        std::unordered_map<u64,OrderLocation> order_map_; // maps order id to its location in OrderBook
        
        u64 next_seq= 1; 
        std::vector<EngineEvent> events_;   // internal event log storing the emitted events

        void HandleSTP(u64& remaining, std::list<Order>& ls,STPPolicy stp);
        void record_trade(const Trade& trade);
        void record_delta(DeltaAction action, Side side, i64 price, u64 order_id, u64 qty_delta, u64 remaining_qty);

        // checks if FOK is possible
        bool has_sufficient_liquidity(u64 user_id,Side side, i64 limit_price, u64 quantity, STPPolicy stp) const; 
};