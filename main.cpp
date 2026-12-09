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

int main() {
    OrderBook ob;

    // Empty book checks
    assert(!ob.best_bid().has_value());
    assert(!ob.best_ask().has_value());
    assert(ob.volume_at(Side::Buy, 100) == 0);

    // Rest two asks at price 105 (FIFO: order 1 before order 2)
    print_trades(ob.add_limit(1, Side::Sell, 105, 20));
    print_trades(ob.add_limit(2, Side::Sell, 105, 30));
    assert(ob.best_ask().value() == 105);
    assert(ob.volume_at(Side::Sell, 105) == 50);

    // Buy 25 at 105: fills order 1 completely (20) and partially fills order 2 (5)
    auto fills = ob.add_limit(3, Side::Buy, 105, 25);
    print_trades(fills);
    assert(fills.size() == 2);
    assert(fills[0].maker_orderid == 1 && fills[0].quantity == 20);
    assert(fills[1].maker_orderid == 2 && fills[1].quantity == 5);
    assert(ob.volume_at(Side::Sell, 105) == 25);

    // Buy 40 at 110: takes remaining 25 at 105, erases 105 level, rests 15 as bid at 110
    fills = ob.add_limit(4, Side::Buy, 110, 40);
    print_trades(fills);
    assert(!ob.best_ask().has_value());
    assert(ob.best_bid().value() == 110);
    assert(ob.volume_at(Side::Buy, 110) == 15);

    std::cout << "All checks passed.\n";
    return 0;
}