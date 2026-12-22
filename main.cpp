#include "order_book.hpp"
#include <cassert>
#include <iostream>

static void assert_strict_monotonic_seq(const std::vector<EngineEvent>& events, u64 start_seq) {
    u64 expected = start_seq;
    for (const auto& ev : events) {
        assert(ev.seq_num == expected);
        if (ev.type == EventType::Trade) {
            assert(ev.trade.quantity > 0);
        } else {
            assert(ev.delta.seq_num == ev.seq_num);
        }
        ++expected;
    }
}

static void test_non_crossing_self_orders() {
    OrderBook ob;
    auto t1 = ob.add_limit(1, 10, Side::Buy, 99, 100, TimeinForce::GTC, STPPolicy::CancelResting);
    auto t2 = ob.add_limit(1, 11, Side::Sell, 101, 100, TimeinForce::GTC, STPPolicy::CancelResting);
    assert(t1.empty() && t2.empty());
    assert(!ob.is_crossed());
    assert(ob.Best_Bid_() == 99);
    assert(ob.Best_Ask_() == 101);
    assert(ob.last_seq_num() == 2);

    auto events = ob.take_events();
    assert(events.size() == 2);
    assert_strict_monotonic_seq(events, 1);
    assert(ob.events().empty());
    std::cout << "[PASS] test_non_crossing_self_orders\n";
}

static void test_stp_cancel_resting() {
    OrderBook ob;
    // User 1 rests Sell 50 @ 100, User 2 rests Sell 50 @ 100 behind it
    ob.add_limit(1, 1, Side::Sell, 100, 50, TimeinForce::GTC, STPPolicy::CancelResting);
    ob.add_limit(2, 2, Side::Sell, 100, 50, TimeinForce::GTC, STPPolicy::CancelResting);

    // User 1 buys 80 @ 100 with CancelResting -> cancels own order 1, fills 50 vs user 2, rests 30 @ 100
    auto trades = ob.add_limit(1, 3, Side::Buy, 100, 80, TimeinForce::GTC, STPPolicy::CancelResting);
    assert(trades.size() == 1);
    assert(trades[0].maker_orderid == 2);
    assert(trades[0].quantity == 50);
    assert(ob.volume_at(Side::Sell, 100) == 0);
    assert(ob.volume_at(Side::Buy, 100) == 30);
    assert(!ob.is_crossed());
    std::cout << "[PASS] test_stp_cancel_resting\n";
}

static void test_stp_cancel_incoming() {
    OrderBook ob;
    ob.add_limit(1, 1, Side::Sell, 100, 50, TimeinForce::GTC, STPPolicy::CancelResting);
    ob.add_limit(2, 2, Side::Sell, 100, 50, TimeinForce::GTC, STPPolicy::CancelResting);

    // User 1 buys 80 @ 100 with CancelIncoming -> stops immediately, resting order 1 stays intact
    auto trades = ob.add_limit(1, 3, Side::Buy, 100, 80, TimeinForce::GTC, STPPolicy::CancelIncoming);
    assert(trades.empty());
    assert(ob.volume_at(Side::Sell, 100) == 100);
    assert(ob.volume_at(Side::Buy, 100) == 0);
    assert(!ob.is_crossed());
    std::cout << "[PASS] test_stp_cancel_incoming\n";
}

static void test_stp_cancel_both() {
    OrderBook ob;
    ob.add_limit(1, 1, Side::Sell, 100, 50, TimeinForce::GTC, STPPolicy::CancelResting);

    // User 1 buys 80 @ 100 with CancelBoth -> cancels order 1 AND drops incoming, level 100 cleaned up
    auto trades = ob.add_limit(1, 2, Side::Buy, 100, 80, TimeinForce::GTC, STPPolicy::CancelBoth);
    assert(trades.empty());
    assert(!ob.Best_Ask_().has_value());
    assert(!ob.Best_Bid_().has_value());
    assert(!ob.is_crossed());
    std::cout << "[PASS] test_stp_cancel_both\n";
}

static void test_stp_decrement_cancel() {
    OrderBook ob;
    // Case 1: maker (100) > incoming (40) -> maker becomes 60, incoming dropped
    ob.add_limit(1, 1, Side::Sell, 100, 100, TimeinForce::GTC, STPPolicy::DecrementCancel);
    auto t1 = ob.add_limit(1, 2, Side::Buy, 100, 40, TimeinForce::GTC, STPPolicy::DecrementCancel);
    assert(t1.empty());
    assert(ob.volume_at(Side::Sell, 100) == 60);
    assert(ob.volume_at(Side::Buy, 100) == 0);

    // Verify last event is Modify with qty_delta == 40 and remaining_quantity == 60
    const auto& evs = ob.events();
    assert(!evs.empty());
    const auto& last = evs.back();
    assert(last.type == EventType::BookDelta);
    assert(last.delta.action == DeltaAction::Modify);
    assert(last.delta.orderId == 1);
    assert(last.delta.quantity_delta == 40);
    assert(last.delta.remaining_quantity == 60);

    // Case 2: maker (60) < incoming (100) -> maker removed, incoming continues with 40 and trades vs user 2
    ob.add_limit(2, 3, Side::Sell, 101, 40, TimeinForce::GTC, STPPolicy::CancelResting);
    auto t2 = ob.add_limit(1, 4, Side::Buy, 101, 100, TimeinForce::GTC, STPPolicy::DecrementCancel);
    assert(t2.size() == 1);
    assert(t2[0].maker_orderid == 3);
    assert(t2[0].quantity == 40);
    assert(ob.volume_at(Side::Sell, 100) == 0);
    assert(ob.volume_at(Side::Sell, 101) == 0);

    // Case 3: maker (50) == incoming (50) -> both gone, empty price level erased
    ob.add_limit(1, 5, Side::Sell, 102, 50, TimeinForce::GTC, STPPolicy::DecrementCancel);
    auto t3 = ob.add_limit(1, 6, Side::Buy, 102, 50, TimeinForce::GTC, STPPolicy::DecrementCancel);
    assert(t3.empty());
    assert(!ob.Best_Ask_().has_value());
    assert(!ob.Best_Bid_().has_value());

    auto drained = ob.take_events();
    assert_strict_monotonic_seq(drained, 1);
    std::cout << "[PASS] test_stp_decrement_cancel\n";
}

static void test_stp_partial_then_self_hit() {
    OrderBook ob;
    // User 2 at 101 (better), User 1 at 102 (worse)
    ob.add_limit(2, 1, Side::Sell, 101, 30, TimeinForce::GTC, STPPolicy::CancelResting);
    ob.add_limit(1, 2, Side::Sell, 102, 50, TimeinForce::GTC, STPPolicy::CancelResting);

    // User 1 buys 60 @ 103 with CancelIncoming -> trades 30 @ 101 with user 2, then stops at 102
    auto trades = ob.add_limit(1, 3, Side::Buy, 103, 60, TimeinForce::GTC, STPPolicy::CancelIncoming);
    assert(trades.size() == 1);
    assert(trades[0].price == 101 && trades[0].quantity == 30);
    assert(ob.volume_at(Side::Sell, 102) == 50);
    assert(ob.volume_at(Side::Buy, 103) == 0);
    std::cout << "[PASS] test_stp_partial_then_self_hit\n";
}

static void test_ioc_partial_no_rest() {
    OrderBook ob;
    ob.add_limit(2, 1, Side::Sell, 100, 40, TimeinForce::GTC, STPPolicy::CancelResting);

    // IOC buys 100 @ 100 -> fills 40, drops remaining 60 (does NOT rest on bid side)
    auto trades = ob.add_limit(1, 2, Side::Buy, 100, 100, TimeinForce::IOC, STPPolicy::CancelResting);
    assert(trades.size() == 1);
    assert(trades[0].quantity == 40);
    assert(ob.volume_at(Side::Sell, 100) == 0);
    assert(ob.volume_at(Side::Buy, 100) == 0);
    assert(!ob.Best_Bid_().has_value());
    std::cout << "[PASS] test_ioc_partial_no_rest\n";
}

static void test_fok_with_stp() {
    OrderBook ob;
    // User 1 rests 100 @ 100, User 2 rests 60 @ 100
    ob.add_limit(1, 1, Side::Sell, 100, 100, TimeinForce::GTC, STPPolicy::CancelResting);
    ob.add_limit(2, 2, Side::Sell, 100, 60, TimeinForce::GTC, STPPolicy::CancelResting);

    // FOK 100 with CancelResting: non-self liquidity is only 60 -> must fail and touch nothing
    auto t1 = ob.add_limit(1, 3, Side::Buy, 100, 100, TimeinForce::FOK, STPPolicy::CancelResting);
    assert(t1.empty());
    assert(ob.volume_at(Side::Sell, 100) == 160);

    // FOK 60 with CancelResting: non-self liquidity is 60 -> cancels own order 1 and fills 60 vs user 2
    auto t2 = ob.add_limit(1, 4, Side::Buy, 100, 60, TimeinForce::FOK, STPPolicy::CancelResting);
    assert(t2.size() == 1);
    assert(t2[0].quantity == 60 && t2[0].maker_orderid == 2);
    assert(ob.volume_at(Side::Sell, 100) == 0);

    // FOK with CancelIncoming hitting self before filling -> must fail and leave resting order intact
    ob.add_limit(1, 5, Side::Sell, 105, 50, TimeinForce::GTC, STPPolicy::CancelResting);
    ob.add_limit(2, 6, Side::Sell, 105, 100, TimeinForce::GTC, STPPolicy::CancelResting);
    auto t3 = ob.add_limit(1, 7, Side::Buy, 105, 50, TimeinForce::FOK, STPPolicy::CancelIncoming);
    assert(t3.empty());
    assert(ob.volume_at(Side::Sell, 105) == 150);
    std::cout << "[PASS] test_fok_with_stp\n";
}

static void test_market_order_stp() {
    OrderBook ob;
    ob.add_limit(1, 1, Side::Buy, 100, 50, TimeinForce::GTC, STPPolicy::CancelResting);
    ob.add_limit(2, 2, Side::Buy, 99, 40, TimeinForce::GTC, STPPolicy::CancelResting);

    // User 1 sends market sell 70 with CancelResting -> cancels own bid 1, fills 40 @ 99 vs user 2
    auto trades = ob.add_market(1, 3, Side::Sell, 70, STPPolicy::CancelResting);
    assert(trades.size() == 1);
    assert(trades[0].price == 99 && trades[0].quantity == 40);
    assert(!ob.Best_Bid_().has_value());
    assert(!ob.is_crossed());
    std::cout << "[PASS] test_market_order_stp\n";
}

static void test_modify_auth_and_stp() {
    OrderBook ob;
    ob.add_limit(1, 1, Side::Buy, 100, 50, TimeinForce::GTC, STPPolicy::CancelBoth);

    // Unauthorized zero-qty cancel must fail and leave order intact
    assert(!ob.modify(999, 1, 100, 0));
    assert(ob.volume_at(Side::Buy, 100) == 50);

    // Authorized qty decrease keeps order alive
    assert(ob.modify(1, 1, 100, 30));
    assert(ob.volume_at(Side::Buy, 100) == 30);

    // Authorized zero-qty cancel succeeds
    assert(ob.modify(1, 1, 100, 0));
    assert(ob.volume_at(Side::Buy, 100) == 0);
    std::cout << "[PASS] test_modify_auth_and_stp\n";
}

int main() {
    test_non_crossing_self_orders();
    test_stp_cancel_resting();
    test_stp_cancel_incoming();
    test_stp_cancel_both();
    test_stp_decrement_cancel();
    test_stp_partial_then_self_hit();
    test_ioc_partial_no_rest();
    test_fok_with_stp();
    test_market_order_stp();
    test_modify_auth_and_stp();
    std::cout << "All Part 4 tests passed.\n";
    return 0;
}