#include "exchange/orderbook.hpp"
#include <cassert>
#include <iostream>

using namespace exchange;

// Helper to create orders
Order make_order(uint64_t id, Side side, int64_t price, uint32_t qty) {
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

void test_empty_book() {
    std::cout << "test_empty_book... ";
    OrderBook book;
    assert(!book.best_bid_price().has_value());
    assert(!book.best_ask_price().has_value());
    assert(!book.spread().has_value());
    assert(book.best_bid_quantity() == 0);
    assert(book.best_ask_quantity() == 0);
    assert(book.total_order_count() == 0);
    std::cout << "PASSED\n";
}

void test_add_single_bid() {
    std::cout << "test_add_single_bid... ";
    OrderBook book;
    auto result = book.add_order(make_order(1, Side::BID, 10000, 100));
    assert(result == OrderResult::SUCCESS);
    assert(book.best_bid_price().value() == 10000);
    assert(book.best_bid_quantity() == 100);
    assert(!book.best_ask_price().has_value());
    assert(book.total_order_count() == 1);
    assert(book.has_order(1));
    std::cout << "PASSED\n";
}

void test_add_single_ask() {
    std::cout << "test_add_single_ask... ";
    OrderBook book;
    auto result = book.add_order(make_order(1, Side::ASK, 10050, 200));
    assert(result == OrderResult::SUCCESS);
    assert(book.best_ask_price().value() == 10050);
    assert(book.best_ask_quantity() == 200);
    assert(!book.best_bid_price().has_value());
    std::cout << "PASSED\n";
}

void test_bid_ordering() {
    std::cout << "test_bid_ordering... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 9900, 100));
    book.add_order(make_order(2, Side::BID, 10000, 100));
    book.add_order(make_order(3, Side::BID, 9950, 100));
    // Best bid should be highest
    assert(book.best_bid_price().value() == 10000);
    assert(book.bid_level_count() == 3);
    std::cout << "PASSED\n";
}

void test_ask_ordering() {
    std::cout << "test_ask_ordering... ";
    OrderBook book;
    book.add_order(make_order(1, Side::ASK, 10100, 100));
    book.add_order(make_order(2, Side::ASK, 10000, 100));
    book.add_order(make_order(3, Side::ASK, 10050, 100));
    // Best ask should be lowest
    assert(book.best_ask_price().value() == 10000);
    assert(book.ask_level_count() == 3);
    std::cout << "PASSED\n";
}

void test_multiple_orders_same_price() {
    std::cout << "test_multiple_orders_same_price... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 10000, 100));
    book.add_order(make_order(2, Side::BID, 10000, 150));
    book.add_order(make_order(3, Side::BID, 10000, 200));
    assert(book.best_bid_quantity() == 450);
    assert(book.bid_level_count() == 1);
    assert(book.total_order_count() == 3);
    std::cout << "PASSED\n";
}

void test_spread() {
    std::cout << "test_spread... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 9950, 100));
    book.add_order(make_order(2, Side::ASK, 10000, 100));
    assert(book.spread().value() == 50);
    std::cout << "PASSED\n";
}

void test_cancel_order() {
    std::cout << "test_cancel_order... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 10000, 100));
    book.add_order(make_order(2, Side::BID, 10000, 150));
    assert(book.total_order_count() == 2);
    assert(book.best_bid_quantity() == 250);

    auto result = book.cancel_order(1);
    assert(result == OrderResult::SUCCESS);
    assert(book.total_order_count() == 1);
    assert(book.best_bid_quantity() == 150);
    assert(!book.has_order(1));
    assert(book.has_order(2));

    result = book.cancel_order(999);
    assert(result == OrderResult::ORDER_NOT_FOUND);
    std::cout << "PASSED\n";
}

void test_cancel_removes_empty_level() {
    std::cout << "test_cancel_removes_empty_level... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 10000, 100));
    book.add_order(make_order(2, Side::BID, 9900, 100));
    assert(book.bid_level_count() == 2);

    book.cancel_order(1);
    assert(book.bid_level_count() == 1);
    assert(book.best_bid_price().value() == 9900);
    std::cout << "PASSED\n";
}

void test_reduce_quantity() {
    std::cout << "test_reduce_quantity... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 10000, 500));
    assert(book.best_bid_quantity() == 500);

    auto result = book.modify_order(1, 300);
    assert(result == OrderResult::SUCCESS);
    assert(book.best_bid_quantity() == 300);

    const Order* o = book.get_order(1);
    assert(o->quantity == 300);

    // Can't increase
    result = book.modify_order(1, 400);
    assert(result == OrderResult::INVALID_QUANTITY);

    // Reduce to 0 = cancel
    result = book.modify_order(1, 0);
    assert(result == OrderResult::SUCCESS);
    assert(!book.has_order(1));
    std::cout << "PASSED\n";
}

void test_duplicate_order_id() {
    std::cout << "test_duplicate_order_id... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 10000, 100));
    auto result = book.add_order(make_order(1, Side::ASK, 10050, 200));
    assert(result == OrderResult::DUPLICATE_ORDER_ID);
    assert(book.total_order_count() == 1);
    std::cout << "PASSED\n";
}

void test_invalid_orders() {
    std::cout << "test_invalid_orders... ";
    OrderBook book;

    Order o = make_order(1, Side::BID, 10000, 0);
    assert(book.add_order(o) == OrderResult::INVALID_QUANTITY);

    o = make_order(2, Side::BID, 0, 100);
    assert(book.add_order(o) == OrderResult::INVALID_PRICE);

    o = make_order(3, Side::BID, -100, 100);
    assert(book.add_order(o) == OrderResult::INVALID_PRICE);
    std::cout << "PASSED\n";
}

void test_fifo_ordering() {
    std::cout << "test_fifo_ordering... ";
    OrderBook book;
    book.add_order(make_order(1, Side::BID, 10000, 100));
    book.add_order(make_order(2, Side::BID, 10000, 200));
    book.add_order(make_order(3, Side::BID, 10000, 300));

    const PriceLevel* level = book.get_price_level(Side::BID, 10000);
    auto it = level->orders.begin();
    assert(it->order_id == 1); ++it;
    assert(it->order_id == 2); ++it;
    assert(it->order_id == 3);
    std::cout << "PASSED\n";
}

void test_remove_front_order() {
    std::cout << "test_remove_front_order... ";
    OrderBook book;
    book.add_order(make_order(1, Side::ASK, 10000, 100));
    book.add_order(make_order(2, Side::ASK, 10000, 200));
    book.add_order(make_order(3, Side::ASK, 10000, 300));

    book.remove_front_order(Side::ASK, 10000);
    assert(book.total_order_count() == 2);
    assert(!book.has_order(1));
    assert(book.has_order(2));
    assert(book.best_ask_quantity() == 500);
    std::cout << "PASSED\n";
}

void test_order_fill_method() {
    std::cout << "test_order_fill_method... ";
    Order o = make_order(1, Side::BID, 10000, 500);

    uint32_t filled = o.fill(200);
    assert(filled == 200);
    assert(o.quantity == 300);
    assert(o.filled_qty == 200);
    assert(!o.is_filled());

    filled = o.fill(500);  // More than remaining
    assert(filled == 300);
    assert(o.quantity == 0);
    assert(o.filled_qty == 500);
    assert(o.is_filled());
    assert(o.original_quantity() == 500);
    std::cout << "PASSED\n";
}

int main() {
    std::cout << "\n=== OrderBook Tests ===\n\n";

    test_empty_book();
    test_add_single_bid();
    test_add_single_ask();
    test_bid_ordering();
    test_ask_ordering();
    test_multiple_orders_same_price();
    test_spread();
    test_cancel_order();
    test_cancel_removes_empty_level();
    test_reduce_quantity();
    test_duplicate_order_id();
    test_invalid_orders();
    test_fifo_ordering();
    test_remove_front_order();
    test_order_fill_method();

    std::cout << "\nAll OrderBook tests PASSED!\n\n";
    return 0;
}