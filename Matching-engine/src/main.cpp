// main.cpp
// Matching Engine Entry Point
//
// This file wires together:
// 1. IPC Server (receives bytes from Go gateway)
// 2. Protocol Parser (bytes -> structs)
// 3. Matching Engine (processes orders, generates trades)
// 4. Protocol Encoder (structs -> bytes for responses)
//
// Build: g++ -std=c++23 -O2 -o matching_engine main.cpp Matchingengine.cpp orderbook.cpp -lfmt

#include <iostream>
#include <chrono>
#include <cstring>
#include <span>

#include "protocol.hpp"
#include "ipc_server.hpp"
#include "Matchingengine.hpp"

// -------------------------------------------------------------------
// Conversion Helpers
// Wire format uses int64 for quantity, domain uses uint32
// -------------------------------------------------------------------

// Convert wire format order to domain order
exchange::Order wireToExchangeOrder(const protocol::WireNewOrder& wire) {
    exchange::Order order;
    order.order_id = wire.order_id;
    order.timestamp = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
    order.side = wire.side;           // Same enum, no conversion needed
    order.type = wire.type;           // Same enum, no conversion needed
    order.price = wire.price;
    order.quantity = static_cast<uint32_t>(wire.quantity);  // int64 -> uint32
    order.filled_qty = 0;
    return order;
}

// Convert domain trade to wire format trade
protocol::WireTrade exchangeToWireTrade(
    const exchange::Trade& trade,
    uint64_t order_id,
    const char* symbol,
    exchange::Side side
) {
    protocol::WireTrade wire;
    wire.order_id = order_id;
    std::memset(wire.symbol, 0, protocol::SYMBOL_SIZE);
    std::strncpy(wire.symbol, symbol, protocol::SYMBOL_SIZE);
    wire.side = side;
    wire.price = trade.price;
    wire.quantity = trade.quantity;
    wire.timestamp = static_cast<int64_t>(trade.timestamp);
    return wire;
}

// -------------------------------------------------------------------
// Message Handler Class
// Receives parsed messages, calls matching engine, sends responses
// -------------------------------------------------------------------

class MessageHandler {
public:
    MessageHandler() = default;

    // Main dispatch function - called by IPC server for each message
    void handleMessage(
        ipc::IPCServer& server,
        int client_fd,
        protocol::MessageType type,
       std::span<const uint8_t> payload,
        std::size_t len
    ) {
        switch (type) {
            case protocol::MessageType::NewOrder:
                handleNewOrder(server, payload.data(), len);
                break;
                
            case protocol::MessageType::CancelOrder:
                handleCancelOrder(server, payload.data(), len);
                break;
                
            default:
                std::cerr << "[Handler] Unknown message type: " 
                          << static_cast<int>(type) << std::endl;
        }
    }

private:
    // Handle incoming new order
    void handleNewOrder(ipc::IPCServer& server, const uint8_t* payload, std::size_t len) {
        // Step 1: Parse wire format
        protocol::WireNewOrder wire = protocol::MessageParser::parseNewOrder(payload, len);
        
        std::cout << "[Handler] NewOrder received:"
                  << " id=" << wire.order_id
                  << " symbol=" << wire.symbol_str()
                  << " side=" << exchange::side_to_string(wire.side)
                  << " type=" << exchange::order_type_to_string(wire.type)
                  << " price=" << wire.price
                  << " qty=" << wire.quantity
                  << std::endl;

        // Step 2: Convert to domain order
        exchange::Order order = wireToExchangeOrder(wire);

        // Step 3: Submit to matching engine
        exchange::MatchResult result = engine_.submit_order(order);

        // Step 4: Send response based on result
        if (result.status == exchange::OrderResult::SUCCESS) {
            // Send ACK
            sendOrderAck(server, wire.order_id);
            
            // Send trade notifications for any fills
            for (const auto& trade : result.trades) {
                sendTrade(server, trade, wire.order_id, wire.symbol, wire.side);
            }
            
            std::cout << "[Handler] Order " << wire.order_id 
                      << " accepted, filled=" << result.filled_quantity
                      << " remaining=" << result.remaining_quantity
                      << " rested=" << (result.rested ? "yes" : "no")
                      << std::endl;
        } else {
            // Send reject with reason
            sendOrderReject(server, wire.order_id, result.status);
            
            std::cout << "[Handler] Order " << wire.order_id 
                      << " rejected: " << exchange::order_result_to_string(result.status)
                      << std::endl;
        }
    }

    // Handle cancel request
    void handleCancelOrder(ipc::IPCServer& server, const uint8_t* payload, std::size_t len) {
        // Step 1: Parse wire format
        protocol::WireCancelOrder wire = protocol::MessageParser::parseCancelOrder(payload, len);
        
        std::cout << "[Handler] CancelOrder received:"
                  << " id=" << wire.order_id
                  << " symbol=" << wire.symbol_str()
                  << std::endl;

        // Step 2: Try to cancel in matching engine
        exchange::OrderResult result = engine_.cancel_order(wire.order_id);

        // Step 3: Send response
        if (result == exchange::OrderResult::SUCCESS) {
            sendCancelAck(server, wire.order_id);
            std::cout << "[Handler] Order " << wire.order_id << " cancelled" << std::endl;
        } else {
            sendCancelReject(server, wire.order_id, result);
            std::cout << "[Handler] Cancel failed for " << wire.order_id 
                      << ": " << exchange::order_result_to_string(result) << std::endl;
        }
    }

    // --- Response senders ---

    void sendOrderAck(ipc::IPCServer& server, uint64_t order_id) {
        protocol::OrderAck ack{order_id};
        auto bytes = protocol::MessageEncoder::encodeOrderAck(ack);
        (void)server.send(bytes);
    }

    void sendOrderReject(ipc::IPCServer& server, uint64_t order_id, exchange::OrderResult reason) {
        protocol::OrderReject reject{order_id, reason};
        auto bytes = protocol::MessageEncoder::encodeOrderReject(reject);
        (void)server.send(bytes);
    }

    void sendTrade(
        ipc::IPCServer& server,
        const exchange::Trade& trade,
        uint64_t order_id,
        const char* symbol,
        exchange::Side side
    ) {
        protocol::WireTrade wire = exchangeToWireTrade(trade, order_id, symbol, side);
        auto bytes = protocol::MessageEncoder::encodeTrade(wire);
        (void)server.send(bytes);
        
        std::cout << "[Handler] Trade sent:"
                  << " trade_id=" << trade.trade_id
                  << " price=" << trade.price
                  << " qty=" << trade.quantity
                  << std::endl;
    }

    void sendCancelAck(ipc::IPCServer& server, uint64_t order_id) {
        protocol::CancelAck ack{order_id};
        auto bytes = protocol::MessageEncoder::encodeCancelAck(ack);
        (void)server.send(bytes);
    }

    void sendCancelReject(ipc::IPCServer& server, uint64_t order_id, exchange::OrderResult reason) {
        protocol::CancelReject reject{order_id, reason};
        auto bytes = protocol::MessageEncoder::encodeCancelReject(reject);
        (void)server.send(bytes);
    }

    // The actual matching engine
    exchange::MatchingEngine engine_;
};

// -------------------------------------------------------------------
// Main Entry Point
// -------------------------------------------------------------------

int main(int argc, char* argv[]) {
    // Socket path - can be overridden via command line
    std::string socket_path = "/tmp/matching-engine.sock";
    if (argc > 1) {
        socket_path = argv[1];
    }

    std::cout << "========================================" << std::endl;
    std::cout << "  Matching Engine Starting" << std::endl;
    std::cout << "  Socket: " << socket_path << std::endl;
    std::cout << "========================================" << std::endl;

    // Create message handler (owns the matching engine)
    MessageHandler handler;

    // Create IPC server
    ipc::IPCServer server(socket_path);

    // Register handler using lambda
    // The lambda captures handler by reference and forwards to handleMessage
    server.setHandler([&handler](
        ipc::IPCServer& srv,
        int client_fd,
        protocol::MessageType type,
        std::span<const uint8_t> payload,
        std::size_t len
    ) {
        handler.handleMessage(srv, client_fd, type, payload, len);
    });

    // Start the server (binds socket, starts listening)
    auto result = server.start();
    if (!result) {
        std::cerr << "Failed to start server: " 
                   << std::endl;
        return 1;
    }

    std::cout << "[Main] Server started, entering event loop..." << std::endl;

    // Run the event loop (blocks until shutdown)
    server.run();

    std::cout << "[Main] Server stopped" << std::endl;
    return 0;
}