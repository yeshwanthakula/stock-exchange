#pragma once
#include <cstdint>
#include <string>
namespace exchange {

enum class Side : uint8_t {
    BID = 0,  // Buy
    ASK = 1   // Sell
};
enum class OrderType : uint8_t {
    LIMIT = 0,
    MARKET = 1
};
enum class OrderResult : uint8_t {
   SUCCESS = 0,
   INVALID_PRICE = 1,
   INVALID_QUANTITY = 2,
   ORDER_NOT_FOUND =3,
   DUPLICATE_ORDER_ID =4,
   NO_LIQUIDITY =5

};

struct Trade {
    uint64_t trade_id;           // Unique trade identifier
    uint64_t timestamp;          // When the trade occurred
    uint64_t bid_order_id;       // The buy order that was matched
    uint64_t ask_order_id;       // The sell order that was matched
    int64_t price;               // Execution price (in cents)
    uint32_t quantity;           // Number of shares traded
};

struct Order {
    uint64_t order_id;
    uint64_t timestamp;
    Side side;
    OrderType type;
    int64_t price;           // In cents; 0 for market orders
    uint32_t quantity;       // Remaining quantity
    uint32_t filled_qty;     // How much has been filled
    
    // Helper to check if order is fully filled
    bool is_filled() const { return quantity == 0; }
    
    // Original quantity for reporting , const is used to indicate that this method does not modify the object
    uint32_t original_quantity() const { return quantity + filled_qty; }

    uint32_t fill(uint32_t fill_qty) {
        uint32_t actual_fill = (fill_qty > quantity) ? quantity : fill_qty;
        quantity -= actual_fill;
        filled_qty += actual_fill;
        return actual_fill;
    }
};
inline const char* side_to_string(Side side) {
    return side == Side::BID ? "BID" : "ASK";
}

inline const char* order_type_to_string(OrderType type) {
    return type == OrderType::LIMIT ? "LIMIT" : "MARKET";
}

inline const char* order_result_to_string(OrderResult result) {
    switch (result) {
        case OrderResult::SUCCESS: return "SUCCESS";
        case OrderResult::INVALID_PRICE: return "INVALID_PRICE";
        case OrderResult::INVALID_QUANTITY: return "INVALID_QUANTITY";
        case OrderResult::ORDER_NOT_FOUND: return "ORDER_NOT_FOUND";
        case OrderResult::DUPLICATE_ORDER_ID: return "DUPLICATE_ORDER_ID";
        case OrderResult::NO_LIQUIDITY: return "NO_LIQUIDITY";
        default: return "UNKNOWN";
    }
}


}