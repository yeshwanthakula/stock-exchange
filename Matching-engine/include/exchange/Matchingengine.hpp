#pragma once
#include "types.hpp"
#include "orderbook.hpp"
#include <vector>
#include <cstdint>
#include <optional>
namespace exchange {


struct MatchResult{
    OrderResult result;
    std::vector<Trade> trades;
    uint32_t filled_quantity;     // Total quantity filled
    uint32_t remaining_quantity;  // Quantity that rested or was rejected
    bool rested;                  // Did remainder go into the book?
    uint64_t resting_order_id;
    OrderResult status;
};

class MatchingEngine{
    public:
        MatchingEngine() = default;
        MatchResult submit_order(const Order& order);
        OrderResult cancel_order(uint64_t order_id);
        // std::vector<Trade> match_order(Order& incoming_order);
        // bool can_match(const Order& incoming , const Order& resting) const;
        // Trade execute_match(Order& incoming , Order& resting);
        std::optional<int64_t> best_bid_price() const {
            return order_book_.best_bid_price();
        }
        std::optional<int64_t> best_ask_price() const {
            return order_book_.best_ask_price();
        }
        const OrderBook& book() const {
            return order_book_;
        }

       //Market data
       std::optional<int64_t> best_bid() const { return order_book_.best_bid_price(); }
    std::optional<int64_t> best_ask() const { return order_book_.best_ask_price(); }
    std::optional<int64_t> spread() const { return order_book_.spread(); }
    uint32_t bid_quantity_at_top() const { return order_book_.best_bid_quantity(); }
    uint32_t ask_quantity_at_top() const { return order_book_.best_ask_quantity(); }



    //stats

          uint64_t total_trades() const { return trade_count_; }
    uint64_t total_volume() const { return total_volume_; }
    size_t order_count() const { return order_book_.total_order_count(); }
    private:
        OrderBook order_book_;
        uint64_t next_trade_id_ = 1;
        uint64_t trade_count_ = 0;
        uint64_t total_volume_ = 0;
        
        std::vector<Trade> match_order(Order& order);
    
    // Check if two orders can match (price crosses)
    bool can_match(const Order& incoming, const Order& resting) const;
    
    // Execute a single match between two orders
    Trade execute_match(Order& incoming, Order& resting);

};



}


