#pragma once
#include <cstdint>
#include"types.hpp"
#include <map>
#include <set>
#include <vector>
#include <optional>
#include<list>
#include <unordered_map>
namespace exchange {
struct PriceLevel
{  // struct of orders at a specific price level
    uint64_t price;
    uint32_t total_quantity;
    std::list<Order> orders; // List of orders at this price level
    uint32_t order_count;
    PriceLevel() = default;
    explicit PriceLevel(uint64_t p) : price(p), total_quantity(0), order_count(0) {}
    bool empty() const { return order_count == 0;}
};

struct OrderLocation {
    Side side;
    int64_t price;
    std::list<Order>::iterator order_iter;
};

struct OrderBook
{
    // constructor
    OrderBook() = default;
    // non copyable
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;
    // movable
    OrderBook(OrderBook&&) = default;
    OrderBook& operator=(OrderBook&&) = default;

    OrderResult add_order( const Order&);
    OrderResult cancel_order(uint64_t order_id);
    OrderResult modify_order(uint64_t order_id, uint32_t new_quantity);

    // Query functions
    std::optional<int64_t> best_bid_price() const;
    std::optional<int64_t> best_ask_price() const;
    uint32_t best_bid_quantity() const;
    uint32_t best_ask_quantity() const;
    std::optional<int64_t> spread() const;
    bool has_order(uint64_t order_id) const;
    const Order* get_order(uint64_t order_id) const;
    const PriceLevel* get_price_level(Side side, int64_t price) const;

    PriceLevel* best_level(Side side);
    const PriceLevel* best_level(Side side) const;
     void remove_front_order(Side side, int64_t price);
    
    size_t bid_level_count() const { return bids_.size(); }
    size_t ask_level_count() const { return asks_.size(); }
    size_t total_order_count() const { return order_index_.size(); }
    OrderResult update_order_quantity(Side side , int64_t price , uint64_t ,uint32_t old_qty,uint32_t new_qty);    
private:
    std::map<uint64_t, PriceLevel, std::greater<uint64_t>> bids_;
    std::map<int64_t, PriceLevel> asks_;
    std::unordered_map<uint64_t, OrderLocation> order_index_; 

    
};

}