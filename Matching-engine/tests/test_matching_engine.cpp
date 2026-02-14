#include "exchange/Matchingengine.hpp"
#include <cassert>
#include <iostream>

using namespace exchange;

Order make_limit(uint64_t id, Side side, int64_t price, uint32_t qty) {
    Order o{};
    o.order_id = id;
    o.timestamp = id * 1000;
    o.side = side;
    o.type = OrderType::LIMIT;
    o.price = price;
    o.quantity = qty;
    o.filled_qty = 0;
    return o;
}

Order make_market(uint64_t id, Side side, uint32_t qty) {
    Order o{};
    o.order_id = id;
    o.timestamp = id * 1000;
    o.side = side;
    o.type = OrderType::MARKET;
    o.price = 0;
    o.quantity = qty;
    o.filled_qty = 0;
    return o;
}

void test_order_rests_no_match() {
    std::cout << "test_order_rests_no_match... ";
    MatchingEngine engine;
    auto result = engine.submit_order(make_limit(1, Side::BID, 10000, 100));
    assert(result.status == OrderResult::SUCCESS);
    assert(result.trades.empty());
    assert(result.filled_quantity == 0);
    assert(result.remaining_quantity == 100);
    assert(result.rested == true);
    assert(result.resting_order_id == 1);
    assert(engine.order_count() == 1);
    std::cout << "PASSED\n";
}

void test_no_match_price_gap() {
    std::cout << "test_no_match_price_gap... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10100, 100));
    auto result = engine.submit_order(make_limit(2, Side::BID, 9900, 100));
    assert(result.trades.empty());
    assert(result.rested == true);
    assert(engine.spread().value() == 200);
    std::cout << "PASSED\n";
}

void test_exact_match() {
    std::cout << "test_exact_match... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 100));
    auto result = engine.submit_order(make_limit(2, Side::BID, 10000, 100));

    assert(result.trades.size() == 1);
    assert(result.filled_quantity == 100);
    assert(result.remaining_quantity == 0);
    assert(result.rested == false);
    assert(result.trades[0].price == 10000);
    assert(result.trades[0].quantity == 100);
    assert(engine.order_count() == 0);
    std::cout << "PASSED\n";
}

void test_partial_fill_incoming() {
    std::cout << "test_partial_fill_incoming... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 50));
    auto result = engine.submit_order(make_limit(2, Side::BID, 10000, 100));

    assert(result.trades.size() == 1);
    assert(result.filled_quantity == 50);
    assert(result.remaining_quantity == 50);
    assert(result.rested == true);
    assert(!engine.best_ask().has_value());
    assert(engine.best_bid().value() == 10000);
    assert(engine.bid_quantity_at_top() == 50);
    std::cout << "PASSED\n";
}

void test_partial_fill_resting() {
    std::cout << "test_partial_fill_resting... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 200));
    auto result = engine.submit_order(make_limit(2, Side::BID, 10000, 50));

    assert(result.filled_quantity == 50);
    assert(result.rested == false);
    assert(engine.ask_quantity_at_top() == 150);
    assert(engine.order_count() == 1);
    std::cout << "PASSED\n";
}

void test_multiple_fills() {
    std::cout << "test_multiple_fills... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 100));
    engine.submit_order(make_limit(2, Side::ASK, 10000, 100));
    engine.submit_order(make_limit(3, Side::ASK, 10050, 100));

    auto result = engine.submit_order(make_limit(4, Side::BID, 10050, 250));

    assert(result.trades.size() == 3);
    assert(result.filled_quantity == 250);
    assert(result.rested == false);

    // FIFO: orders 1, 2, then 3
    assert(result.trades[0].ask_order_id == 1);
    assert(result.trades[0].price == 10000);
    assert(result.trades[1].ask_order_id == 2);
    assert(result.trades[1].price == 10000);
    assert(result.trades[2].ask_order_id == 3);
    assert(result.trades[2].price == 10050);
    assert(result.trades[2].quantity == 50);
    std::cout << "PASSED\n";
}

void test_price_improvement() {
    std::cout << "test_price_improvement... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 9900, 100));
    auto result = engine.submit_order(make_limit(2, Side::BID, 10100, 100));

    // Trade at resting price (9900), not incoming limit (10100)
    assert(result.trades[0].price == 9900);
    std::cout << "PASSED\n";
}

void test_market_order_full() {
    std::cout << "test_market_order_full... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 100));
    engine.submit_order(make_limit(2, Side::ASK, 10050, 100));

    auto result = engine.submit_order(make_market(3, Side::BID, 150));

    assert(result.status == OrderResult::SUCCESS);
    assert(result.trades.size() == 2);
    assert(result.filled_quantity == 150);
    assert(result.rested == false);
    std::cout << "PASSED\n";
}

void test_market_order_no_liquidity() {
    std::cout << "test_market_order_no_liquidity... ";
    MatchingEngine engine;
    auto result = engine.submit_order(make_market(1, Side::BID, 100));
    assert(result.status == OrderResult::NO_LIQUIDITY);
    assert(result.trades.empty());
    std::cout << "PASSED\n";
}

void test_market_order_partial() {
    std::cout << "test_market_order_partial... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 50));

    auto result = engine.submit_order(make_market(2, Side::BID, 100));

    assert(result.status == OrderResult::SUCCESS);
    assert(result.filled_quantity == 50);
    assert(result.remaining_quantity == 50);
    assert(result.rested == false);
    std::cout << "PASSED\n";
}

void test_sell_side_matching() {
    std::cout << "test_sell_side_matching... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::BID, 10000, 100));
    engine.submit_order(make_limit(2, Side::BID, 9900, 100));

    auto result = engine.submit_order(make_limit(3, Side::ASK, 9900, 150));

    assert(result.trades.size() == 2);
    assert(result.trades[0].bid_order_id == 1);  // Best bid first
    assert(result.trades[0].price == 10000);
    assert(result.trades[1].bid_order_id == 2);
    assert(result.trades[1].price == 9900);
    std::cout << "PASSED\n";
}

void test_cancel_order() {
    std::cout << "test_cancel_order... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::BID, 10000, 100));
    assert(engine.order_count() == 1);

    auto result = engine.cancel_order(1);
    assert(result == OrderResult::SUCCESS);
    assert(engine.order_count() == 0);

    result = engine.cancel_order(999);
    assert(result == OrderResult::ORDER_NOT_FOUND);
    std::cout << "PASSED\n";
}

void test_statistics() {
    std::cout << "test_statistics... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 100));
    engine.submit_order(make_limit(2, Side::BID, 10000, 100));

    assert(engine.total_trades() == 1);
    assert(engine.total_volume() == 100);

    engine.submit_order(make_limit(3, Side::ASK, 10000, 200));
    engine.submit_order(make_limit(4, Side::BID, 10000, 150));

    assert(engine.total_trades() == 2);
    assert(engine.total_volume() == 250);
    std::cout << "PASSED\n";
}

void test_trade_ids() {
    std::cout << "test_trade_ids... ";
    MatchingEngine engine;
    engine.submit_order(make_limit(1, Side::ASK, 10000, 100));
    auto r1 = engine.submit_order(make_limit(2, Side::BID, 10000, 50));

    engine.submit_order(make_limit(3, Side::ASK, 10000, 100));
    auto r2 = engine.submit_order(make_limit(4, Side::BID, 10000, 50));

    assert(r1.trades[0].trade_id == 1);
    assert(r2.trades[0].trade_id == 2);
    std::cout << "PASSED\n";
}

int main() {
    std::cout << "\n=== MatchingEngine Tests ===\n\n";

    test_order_rests_no_match();
    test_no_match_price_gap();
    test_exact_match();
    test_partial_fill_incoming();
    test_partial_fill_resting();
    test_multiple_fills();
    test_price_improvement();
    test_market_order_full();
    test_market_order_no_liquidity();
    test_market_order_partial();
    test_sell_side_matching();
    test_cancel_order();
    test_statistics();
    test_trade_ids();

    std::cout << "\nAll MatchingEngine tests PASSED!\n\n";
    return 0;
}