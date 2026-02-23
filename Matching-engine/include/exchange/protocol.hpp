// protocol.hpp
// Binary protocol definitions for C++ matching engine
// Uses exchange::Side and exchange::OrderType directly from types.hpp
//
// Wire Format:
// ┌──────────┬──────────┬───────────────────────────────────┐
// │  Length  │   Type   │            Payload                │
// │  4 bytes │  1 byte  │         (Length - 1) bytes        │
// │  uint32  │  uint8   │                                   │
// └──────────┴──────────┴───────────────────────────────────┘
//
// All multi-byte integers are BIG ENDIAN (network byte order)

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <arpa/inet.h>

// Use the domain types directly - no translation needed!
#include "types.hpp"

namespace protocol {

// -------------------------------------------------------------------
// Constants
// -------------------------------------------------------------------

constexpr std::size_t SYMBOL_SIZE = 8; // compile time constant for symbol field size
constexpr std::size_t HEADER_SIZE = 5;  // 4 bytes length + 1 byte type

// -------------------------------------------------------------------
// Message Types (first byte of payload after length header)
// -------------------------------------------------------------------

enum class MessageType : uint8_t {
    NewOrder     = 0x01,
    CancelOrder  = 0x02,
    OrderAck     = 0x03,
    OrderReject  = 0x04,
    Trade        = 0x05,
    CancelAck    = 0x06,
    CancelReject = 0x07
};

// -------------------------------------------------------------------
// Byte Order Helpers
// -------------------------------------------------------------------

namespace detail {

[[nodiscard]] inline bool is_little_endian() noexcept {
    static constexpr uint32_t test = 1;
    return *reinterpret_cast<const uint8_t*>(&test) == 1;
}

[[nodiscard]] inline uint64_t swap64(uint64_t value) noexcept {
    return ((value & 0xFF00000000000000ULL) >> 56) |
           ((value & 0x00FF000000000000ULL) >> 40) |
           ((value & 0x0000FF0000000000ULL) >> 24) |
           ((value & 0x000000FF00000000ULL) >> 8)  |
           ((value & 0x00000000FF000000ULL) << 8)  |
           ((value & 0x0000000000FF0000ULL) << 24) |
           ((value & 0x000000000000FF00ULL) << 40) |
           ((value & 0x00000000000000FFULL) << 56);
}

}  // namespace detail

// Host to Network (64-bit)
[[nodiscard]] inline uint64_t to_network64(uint64_t value) noexcept {
    return detail::is_little_endian() ? detail::swap64(value) : value;
}

// Network to Host (64-bit)
[[nodiscard]] inline uint64_t from_network64(uint64_t value) noexcept {
    return detail::is_little_endian() ? detail::swap64(value) : value;
}

// -------------------------------------------------------------------
// Wire Format Structures (for parsing incoming messages)
// These mirror what Go sends over the wire
// -------------------------------------------------------------------

struct WireNewOrder {
    uint64_t order_id;
    char symbol[SYMBOL_SIZE];
    exchange::Side side;          // Using exchange types directly!
    int64_t price;
    int64_t quantity;
    exchange::OrderType type;     // Using exchange types directly!

    [[nodiscard]] std::string symbol_str() const {
        std::size_t len = 0;
        while (len < SYMBOL_SIZE && symbol[len] != '\0') ++len;
        return std::string(symbol, len);
    }
};

struct WireCancelOrder {
    uint64_t order_id;
    char symbol[SYMBOL_SIZE];

    [[nodiscard]] std::string symbol_str() const {
        std::size_t len = 0;
        while (len < SYMBOL_SIZE && symbol[len] != '\0') ++len;
        return std::string(symbol, len);
    }
};

// -------------------------------------------------------------------
// Response Structures (for sending back to Go)
// -------------------------------------------------------------------

struct OrderAck {
    uint64_t order_id;
};

struct OrderReject {
    uint64_t order_id;
    exchange::OrderResult reason;  // Using exchange types directly!
};

struct CancelAck {
    uint64_t order_id;
};

struct CancelReject {
    uint64_t order_id;
    exchange::OrderResult reason;
};

// Trade notification - maps from exchange::Trade
struct WireTrade {
    uint64_t order_id;            // Which order this trade is for
    char symbol[SYMBOL_SIZE];
    exchange::Side side;
    int64_t price;
    int64_t quantity;
    int64_t timestamp;            // Unix nanoseconds
};

// -------------------------------------------------------------------
// Parser: bytes -> structs
// -------------------------------------------------------------------

class MessageParser {
public:
    // Parse NewOrder from wire bytes  and make it as a struct (payload after type byte)
    [[nodiscard]] static WireNewOrder parseNewOrder(const uint8_t* data, std::size_t len) {
        WireNewOrder order{};
        
        // NewOrder payload: order_id(8) + symbol(8) + side(1) + price(8) + qty(8) + type(1) = 34 bytes
        if (len < 34) return order;

        std::size_t offset = 0;

        // order_id (8 bytes, big-endian)
        uint64_t order_id_be;
        std::memcpy(&order_id_be, data + offset, 8);
        order.order_id = from_network64(order_id_be);
        offset += 8;

        // symbol (8 bytes, raw copy)
        std::memcpy(order.symbol, data + offset, SYMBOL_SIZE);
        offset += SYMBOL_SIZE;

        // side (1 byte) - directly maps to exchange::Side
        order.side = static_cast<exchange::Side>(data[offset]);
        offset += 1;

        // price (8 bytes, big-endian)
        uint64_t price_be;
        std::memcpy(&price_be, data + offset, 8);
        order.price = static_cast<int64_t>(from_network64(price_be));
        offset += 8;

        // quantity (8 bytes, big-endian)
        uint64_t qty_be;
        std::memcpy(&qty_be, data + offset, 8);
        order.quantity = static_cast<int64_t>(from_network64(qty_be));
        offset += 8;

        // type (1 byte) - directly maps to exchange::OrderType
        order.type = static_cast<exchange::OrderType>(data[offset]);

        return order;
    }

    // Parse CancelOrder from wire bytes
    [[nodiscard]] static WireCancelOrder parseCancelOrder(const uint8_t* data, std::size_t len) {
        WireCancelOrder cancel{};
        
        // CancelOrder payload: order_id(8) + symbol(8) = 16 bytes
        if (len < 16) return cancel;

        std::size_t offset = 0;

        // order_id
        uint64_t order_id_be;
        std::memcpy(&order_id_be, data + offset, 8);
        cancel.order_id = from_network64(order_id_be);
        offset += 8;

        // symbol
        std::memcpy(cancel.symbol, data + offset, SYMBOL_SIZE);

        return cancel;
    }
};

// -------------------------------------------------------------------
// Encoder: structs -> bytes
// -------------------------------------------------------------------

class MessageEncoder {
    // this class encodes the response messages to be sent over the wire
public:
    // -------------------------------------------------------------------
    // ZMQ versions (no length prefix - ZMQ handles framing)
    // -------------------------------------------------------------------

    [[nodiscard]] static std::vector<uint8_t> encodeOrderAckZMQ(const OrderAck& ack) {
        // type(1) + order_id(8) = 9 bytes
        std::vector<uint8_t> buf(9);
        buf[0] = static_cast<uint8_t>(MessageType::OrderAck);
        uint64_t order_id_be = to_network64(ack.order_id);
        std::memcpy(buf.data() + 1, &order_id_be, 8);
        return buf;
    }

    [[nodiscard]] static std::vector<uint8_t> encodeOrderRejectZMQ(const OrderReject& reject) {
        // type(1) + order_id(8) + reason(1) = 10 bytes
        std::vector<uint8_t> buf(10);
        buf[0] = static_cast<uint8_t>(MessageType::OrderReject);
        uint64_t order_id_be = to_network64(reject.order_id);
        std::memcpy(buf.data() + 1, &order_id_be, 8);
        buf[9] = static_cast<uint8_t>(reject.reason);
        return buf;
    }

    [[nodiscard]] static std::vector<uint8_t> encodeTradeZMQ(const WireTrade& trade) {
        // type(1) + order_id(8) + symbol(8) + side(1) + price(8) + qty(8) + ts(8) = 42 bytes
        std::vector<uint8_t> buf(42);
        std::size_t offset = 0;

        buf[offset++] = static_cast<uint8_t>(MessageType::Trade);

        uint64_t order_id_be = to_network64(trade.order_id);
        std::memcpy(buf.data() + offset, &order_id_be, 8);
        offset += 8;

        std::memcpy(buf.data() + offset, trade.symbol, SYMBOL_SIZE);
        offset += SYMBOL_SIZE;

        buf[offset++] = static_cast<uint8_t>(trade.side);

        uint64_t price_be = to_network64(static_cast<uint64_t>(trade.price));
        std::memcpy(buf.data() + offset, &price_be, 8);
        offset += 8;

        uint64_t qty_be = to_network64(static_cast<uint64_t>(trade.quantity));
        std::memcpy(buf.data() + offset, &qty_be, 8);
        offset += 8;

        uint64_t ts_be = to_network64(static_cast<uint64_t>(trade.timestamp));
        std::memcpy(buf.data() + offset, &ts_be, 8);

        return buf;
    }

    [[nodiscard]] static std::vector<uint8_t> encodeCancelAckZMQ(const CancelAck& ack) {
        std::vector<uint8_t> buf(9);
        buf[0] = static_cast<uint8_t>(MessageType::CancelAck);
        uint64_t order_id_be = to_network64(ack.order_id);
        std::memcpy(buf.data() + 1, &order_id_be, 8);
        return buf;
    }

    [[nodiscard]] static std::vector<uint8_t> encodeCancelRejectZMQ(const CancelReject& reject) {
        std::vector<uint8_t> buf(10);
        buf[0] = static_cast<uint8_t>(MessageType::CancelReject);
        uint64_t order_id_be = to_network64(reject.order_id);
        std::memcpy(buf.data() + 1, &order_id_be, 8);
        buf[9] = static_cast<uint8_t>(reject.reason);
        return buf;
    }

    // -------------------------------------------------------------------
    // Original versions with length prefix (for backward compatibility)
    // -------------------------------------------------------------------

    // Encode OrderAck response
    [[nodiscard]] static std::vector<uint8_t> encodeOrderAck(const OrderAck& ack) {
        // Total: header(5) + order_id(8) = 13 bytes
        std::vector<uint8_t> buf(HEADER_SIZE + 8);

        // Length = type(1) + payload(8) = 9
        uint32_t length = htonl(9);
        std::memcpy(buf.data(), &length, 4);

        // Type (without static_cast , enum conversion fails in C++20)
        buf[4] = static_cast<uint8_t>(MessageType::OrderAck);

        // order_id
        uint64_t order_id_be = to_network64(ack.order_id);
        std::memcpy(buf.data() + 5, &order_id_be, 8);

        return buf;
    }

    // Encode OrderReject response
    [[nodiscard]] static std::vector<uint8_t> encodeOrderReject(const OrderReject& reject) {
        // Total: header(5) + order_id(8) + reason(1) = 14 bytes
        std::vector<uint8_t> buf(HEADER_SIZE + 9);

        // Length = type(1) + order_id(8) + reason(1) = 10
        uint32_t length = htonl(10);
        std::memcpy(buf.data(), &length, 4);

        // Type
        buf[4] = static_cast<uint8_t>(MessageType::OrderReject);

        // order_id
        uint64_t order_id_be = to_network64(reject.order_id);
        std::memcpy(buf.data() + 5, &order_id_be, 8);

        // reason
        buf[13] = static_cast<uint8_t>(reject.reason);

        return buf;
    }

    // Encode Trade notification
    [[nodiscard]] static std::vector<uint8_t> encodeTrade(const WireTrade& trade) {
        // Payload: order_id(8) + symbol(8) + side(1) + price(8) + qty(8) + ts(8) = 41
        std::vector<uint8_t> buf(HEADER_SIZE + 41);

        // Length = type(1) + payload(41) = 42
        uint32_t length = htonl(42);
        std::memcpy(buf.data(), &length, 4);

        // Type
        buf[4] = static_cast<uint8_t>(MessageType::Trade);

        std::size_t offset = 5;

        // order_id
        uint64_t order_id_be = to_network64(trade.order_id);
        std::memcpy(buf.data() + offset, &order_id_be, 8);
        offset += 8;

        // symbol
        std::memcpy(buf.data() + offset, trade.symbol, SYMBOL_SIZE);
        offset += SYMBOL_SIZE;

        // side
        buf[offset] = static_cast<uint8_t>(trade.side);
        offset += 1;

        // price
        uint64_t price_be = to_network64(static_cast<uint64_t>(trade.price));
        std::memcpy(buf.data() + offset, &price_be, 8);
        offset += 8;

        // quantity
        uint64_t qty_be = to_network64(static_cast<uint64_t>(trade.quantity));
        std::memcpy(buf.data() + offset, &qty_be, 8);
        offset += 8;

        // timestamp
        uint64_t ts_be = to_network64(static_cast<uint64_t>(trade.timestamp));
        std::memcpy(buf.data() + offset, &ts_be, 8);

        return buf;
    }

    // Encode CancelAck response
    [[nodiscard]] static std::vector<uint8_t> encodeCancelAck(const CancelAck& ack) {
        std::vector<uint8_t> buf(HEADER_SIZE + 8);

        uint32_t length = htonl(9);
        std::memcpy(buf.data(), &length, 4);

        buf[4] = static_cast<uint8_t>(MessageType::CancelAck);

        uint64_t order_id_be = to_network64(ack.order_id);
        std::memcpy(buf.data() + 5, &order_id_be, 8);

        return buf;
    }

    // Encode CancelReject response
    [[nodiscard]] static std::vector<uint8_t> encodeCancelReject(const CancelReject& reject) {
        std::vector<uint8_t> buf(HEADER_SIZE + 9);

        uint32_t length = htonl(10);
        std::memcpy(buf.data(), &length, 4);

        buf[4] = static_cast<uint8_t>(MessageType::CancelReject);

        uint64_t order_id_be = to_network64(reject.order_id);
        std::memcpy(buf.data() + 5, &order_id_be, 8);

        buf[13] = static_cast<uint8_t>(reject.reason);

        return buf;
    }
};

}  // namespace protocol