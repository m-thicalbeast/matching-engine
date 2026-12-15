#include "order_book.hpp"

#include <cassert>
#include <iostream>

static void print_trades(const std::vector<Trade>& trades) {
    for (const auto& t : trades) {
        std::cout << "TRADE taker=" << t.taker_orderid
                  << " maker=" << t.maker_orderid
                  << " px=" << t.price
                  << " qty=" << t.quantity
                  << " side=" << (t.agressor_side == Side::Buy ? "Buy" : "Sell")
                  << "\n";
    }
}

static void test_step1_limit_and_fifo() {
    OrderBook ob;
    const OrderBook& cob = ob; // verify const-correctness of query methods

    // Empty book checks
    assert(!cob.Best_Bid_().has_value());
    assert(!cob.Best_Ask_().has_value());
    assert(cob.volume_at(Side::Buy, 100) == 0);
    assert(!cob.is_crossed());

    // Rest two asks at price 105 (FIFO: order 1 before order 2)
    print_trades(ob.add_limit(1, Side::Sell, 105, 20, TimeinForce::GTC));
    assert(!cob.is_crossed()); // one-sided ask book
    print_trades(ob.add_limit(2, Side::Sell, 105, 30, TimeinForce::GTC));
    assert(cob.Best_Ask_().value() == 105);
    assert(cob.volume_at(Side::Sell, 105) == 50);
    assert(!cob.is_crossed());

    // Buy 25 at 105: fills order 1 completely (20) and partially fills order 2 (5)
    auto fills = ob.add_limit(3, Side::Buy, 105, 25, TimeinForce::GTC);
    print_trades(fills);
    assert(fills.size() == 2);
    assert(fills[0].maker_orderid == 1 && fills[0].quantity == 20 && fills[0].agressor_side == Side::Buy);
    assert(fills[1].maker_orderid == 2 && fills[1].quantity == 5 && fills[1].agressor_side == Side::Buy);
    assert(cob.volume_at(Side::Sell, 105) == 25);
    assert(!cob.is_crossed());

    // Fully filled maker (id 1) must not be cancellable
    assert(!ob.cancel(1));

    // Buy 40 at 110: takes remaining 25 at 105, erases 105 level, rests 15 as bid at 110
    fills = ob.add_limit(4, Side::Buy, 110, 40, TimeinForce::GTC);
    print_trades(fills);
    assert(fills.size() == 1);
    assert(fills[0].maker_orderid == 2 && fills[0].price == 105 && fills[0].quantity == 25);
    assert(!cob.Best_Ask_().has_value());
    assert(cob.Best_Bid_().value() == 110);
    assert(cob.volume_at(Side::Buy, 110) == 15);
    assert(!cob.is_crossed());
    assert(!ob.cancel(2));
}

static void test_cancel() {
    OrderBook ob;

    // Cancelling on an empty book or unknown ID returns false
    assert(!ob.cancel(999));

    // Add multiple bids across two price levels
    ob.add_limit(10, Side::Buy, 100, 15, TimeinForce::GTC);
    ob.add_limit(11, Side::Buy, 100, 25, TimeinForce::GTC);
    ob.add_limit(12, Side::Buy, 98, 40, TimeinForce::GTC);
    assert(ob.Best_Bid_().value() == 100);
    assert(ob.volume_at(Side::Buy, 100) == 40);
    assert(!ob.is_crossed());

    // Cancel first order at 100; level stays alive with order 11
    assert(ob.cancel(10));
    assert(!ob.cancel(10)); // double-cancel must return false
    assert(ob.Best_Bid_().value() == 100);
    assert(ob.volume_at(Side::Buy, 100) == 25);

    // Cancel last order at 100; empty price level must be erased so best bid drops to 98
    assert(ob.cancel(11));
    assert(ob.volume_at(Side::Buy, 100) == 0);
    assert(ob.Best_Bid_().value() == 98);
    assert(!ob.is_crossed());

    // Cancel final order at 98; book becomes completely empty
    assert(ob.cancel(12));
    assert(!ob.Best_Bid_().has_value());
    assert(!ob.is_crossed());

    // Verify same empty-level cleanup on the ask side
    ob.add_limit(20, Side::Sell, 102, 10, TimeinForce::GTC);
    ob.add_limit(21, Side::Sell, 104, 20, TimeinForce::GTC);
    assert(ob.Best_Ask_().value() == 102);
    assert(ob.cancel(20));
    assert(ob.Best_Ask_().value() == 104);
    assert(ob.cancel(21));
    assert(!ob.Best_Ask_().has_value());
    assert(!ob.is_crossed());
}

static void test_market_orders() {
    OrderBook ob;

    // Market order on an empty book produces no trades and leaves book empty
    auto empty_fills = ob.add_market(100, Side::Buy, 50);
    assert(empty_fills.empty());
    assert(!ob.Best_Bid_().has_value());
    assert(!ob.Best_Ask_().has_value());
    assert(!ob.is_crossed());

    // Seed ask book across two levels with multiple orders at the top level
    ob.add_limit(1, Side::Sell, 101, 10, TimeinForce::GTC);
    ob.add_limit(2, Side::Sell, 101, 15, TimeinForce::GTC);
    ob.add_limit(3, Side::Sell, 103, 30, TimeinForce::GTC);

    // Zero-quantity market order is a no-op
    assert(ob.add_market(101, Side::Buy, 0).empty());
    assert(ob.volume_at(Side::Sell, 101) == 25);

    // Buy market order of 35 sweeps all 25 at 101 (orders 1 & 2) + 10 from order 3 at 103
    auto fills = ob.add_market(102, Side::Buy, 35);
    print_trades(fills);
    assert(fills.size() == 3);
    assert(fills[0].maker_orderid == 1 && fills[0].price == 101 && fills[0].quantity == 10 && fills[0].agressor_side == Side::Buy);
    assert(fills[1].maker_orderid == 2 && fills[1].price == 101 && fills[1].quantity == 15 && fills[1].agressor_side == Side::Buy);
    assert(fills[2].maker_orderid == 3 && fills[2].price == 103 && fills[2].quantity == 10 && fills[2].agressor_side == Side::Buy);

    assert(ob.volume_at(Side::Sell, 101) == 0);
    assert(ob.Best_Ask_().value() == 103);
    assert(ob.volume_at(Side::Sell, 103) == 20);
    assert(!ob.cancel(1)); // swept makers removed from order_map_
    assert(!ob.cancel(2));
    assert(!ob.is_crossed());

    // Oversized sell market order sweeps entire bid book and drops unfilled remainder
    ob.add_limit(4, Side::Buy, 99, 12, TimeinForce::GTC);
    ob.add_limit(5, Side::Buy, 97, 8, TimeinForce::GTC);
    assert(!ob.is_crossed());

    fills = ob.add_market(103, Side::Sell, 50); // only 20 total bid liquidity exists
    print_trades(fills);
    assert(fills.size() == 2);
    assert(fills[0].maker_orderid == 4 && fills[0].price == 99 && fills[0].quantity == 12 && fills[0].agressor_side == Side::Sell);
    assert(fills[1].maker_orderid == 5 && fills[1].price == 97 && fills[1].quantity == 8 && fills[1].agressor_side == Side::Sell);

    // Unfilled 30 units must be dropped (not rested on the ask side)
    assert(!ob.Best_Bid_().has_value());
    assert(ob.Best_Ask_().value() == 103);
    assert(ob.volume_at(Side::Sell, 103) == 20);
    assert(!ob.cancel(4));
    assert(!ob.cancel(5));
    assert(!ob.is_crossed());
}

static void test_book_invariants() {
    OrderBook ob;

    // Non-overlapping two-sided book
    ob.add_limit(1, Side::Buy, 100, 10, TimeinForce::GTC);
    ob.add_limit(2, Side::Sell, 102, 10, TimeinForce::GTC);
    assert(ob.Best_Bid_().value() == 100);
    assert(ob.Best_Ask_().value() == 102);
    assert(!ob.is_crossed());

    // Limit order matching exact best ask executes immediately, never leaving a locked book
    auto fills = ob.add_limit(3, Side::Buy, 102, 10, TimeinForce::GTC);
    assert(fills.size() == 1);
    assert(ob.Best_Bid_().value() == 100);
    assert(!ob.Best_Ask_().has_value());
    assert(!ob.is_crossed());
}

static void test_time_in_force() {
    // 1. FOK fails atomically when liquidity within price limit is insufficient
    {
        OrderBook ob;
        ob.add_limit(1, Side::Sell, 100, 5, TimeinForce::GTC);
        ob.add_limit(2, Side::Sell, 101, 4, TimeinForce::GTC); // only 9 available <= 101

        auto fills = ob.add_limit(3, Side::Buy, 101, 10, TimeinForce::FOK);
        print_trades(fills);
        assert(fills.empty());
        assert(ob.volume_at(Side::Sell, 100) == 5);
        assert(ob.volume_at(Side::Sell, 101) == 4);
        assert(!ob.Best_Bid_().has_value());
        assert(!ob.is_crossed());
    }

    // 2. FOK ignores liquidity above limit price
    {
        OrderBook ob;
        ob.add_limit(1, Side::Sell, 100, 5, TimeinForce::GTC);
        ob.add_limit(2, Side::Sell, 105, 20, TimeinForce::GTC); // above limit 101

        auto fills = ob.add_limit(3, Side::Buy, 101, 10, TimeinForce::FOK);
        print_trades(fills);
        assert(fills.empty());
        assert(ob.volume_at(Side::Sell, 100) == 5);
        assert(ob.volume_at(Side::Sell, 105) == 20);
        assert(!ob.is_crossed());
    }

    // 3. FOK succeeds across multiple valid price levels and consumes exact quantity
    {
        OrderBook ob;
        ob.add_limit(1, Side::Sell, 100, 5, TimeinForce::GTC);
        ob.add_limit(2, Side::Sell, 102, 7, TimeinForce::GTC);

        auto fills = ob.add_limit(3, Side::Buy, 102, 10, TimeinForce::FOK);
        print_trades(fills);
        assert(fills.size() == 2);
        assert(fills[0].maker_orderid == 1 && fills[0].price == 100 && fills[0].quantity == 5);
        assert(fills[1].maker_orderid == 2 && fills[1].price == 102 && fills[1].quantity == 5);
        assert(ob.volume_at(Side::Sell, 100) == 0);
        assert(ob.volume_at(Side::Sell, 102) == 2);
        assert(!ob.Best_Bid_().has_value());
        assert(!ob.is_crossed());
    }

    // 4. IOC partially fills and cancels leftover without resting
    {
        OrderBook ob;
        ob.add_limit(1, Side::Sell, 100, 4, TimeinForce::GTC);

        auto fills = ob.add_limit(2, Side::Buy, 105, 10, TimeinForce::IOC);
        print_trades(fills);
        assert(fills.size() == 1);
        assert(fills[0].maker_orderid == 1 && fills[0].price == 100 && fills[0].quantity == 4);
        assert(ob.volume_at(Side::Buy, 105) == 0);
        assert(!ob.Best_Bid_().has_value());
        assert(!ob.Best_Ask_().has_value());
        assert(!ob.is_crossed());
    }

    // 5. IOC with no matching price does not rest on the book
    {
        OrderBook ob;
        ob.add_limit(1, Side::Sell, 110, 5, TimeinForce::GTC);

        auto fills = ob.add_limit(2, Side::Buy, 105, 5, TimeinForce::IOC);
        print_trades(fills);
        assert(fills.empty());
        assert(!ob.Best_Bid_().has_value());
        assert(ob.Best_Ask_().value() == 110);
        assert(!ob.is_crossed());
    }
}

int main() {
    test_step1_limit_and_fifo();
    test_cancel();
    test_market_orders();
    test_book_invariants();
    test_time_in_force();

    std::cout << "All Step 1, Step 2 & Step 3 checks passed.\n";
    return 0;
}