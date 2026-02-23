// main_zmq.cpp
// Matching Engine with ZMQ
//
// Build: g++ -std=c++17 -O2 -o matching_engine main_zmq.cpp Matchingengine.cpp orderbook.cpp -lzmq -lfmt
//
// Requires: sudo apt-get install libzmq3-dev cppzmq-dev (Ubuntu)
//           brew install cppzmq (macOS)

#include <iostream>
#include <chrono>
#include <cstring>
#include <string>
#include <vector>
#include <csignal>

#include <zmq.hpp>

#include "protocol.hpp"
#include "Matchingengine.hpp"

static volatile bool g_running = true;

void signal_handler(int) {
    g_running = false;
}

// -------------------------------------------------------------------
// Conversion Helper
// -------------------------------------------------------------------

exchange::Order wireToExchangeOrder(const protocol::WireNewOrder& wire) {
    exchange::Order order;
    order.order_id = wire.order_id;
    order.timestamp = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
    order.side = wire.side;
    order.type = wire.type;
    order.price = wire.price;
    order.quantity = static_cast<uint32_t>(wire.quantity);
    order.filled_qty = 0;
    return order;
}

// -------------------------------------------------------------------
// Message Handler
// -------------------------------------------------------------------

class MessageHandler {
public:
    std::vector<uint8_t> handleMessage(const uint8_t* data, std::size_t len) {
        if (len < 1) return {};

        auto type = static_cast<protocol::MessageType>(data[0]);
        const uint8_t* payload = data + 1;
        std::size_t payload_len = len - 1;

        switch (type) {
            case protocol::MessageType::NewOrder:
                return handleNewOrder(payload, payload_len);
            case protocol::MessageType::CancelOrder:
                return handleCancelOrder(payload, payload_len);
            default:
                std::cerr << "[Handler] Unknown type: " << static_cast<int>(type) << std::endl;
                return {};
        }
    }

private:
    std::vector<uint8_t> handleNewOrder(const uint8_t* payload, std::size_t len) {
        protocol::WireNewOrder wire = protocol::MessageParser::parseNewOrder(payload, len);
        
        std::cout << "[Handler] NewOrder:"
                  << " id=" << wire.order_id
                  << " symbol=" << wire.symbol_str()
                  << " side=" << exchange::side_to_string(wire.side)
                  << " price=" << wire.price
                  << " qty=" << wire.quantity
                  << std::endl;

        exchange::Order order = wireToExchangeOrder(wire);
        exchange::MatchResult result = engine_.submit_order(order);

        if (result.status == exchange::OrderResult::SUCCESS) {
            protocol::OrderAck ack{wire.order_id};
            std::cout << "[Handler] Order " << wire.order_id 
                      << " ACK, filled=" << result.filled_quantity << std::endl;
            return protocol::MessageEncoder::encodeOrderAckZMQ(ack);
        } else {
            protocol::OrderReject reject{wire.order_id, result.status};
            std::cout << "[Handler] Order " << wire.order_id 
                      << " REJECT: " << exchange::order_result_to_string(result.status) << std::endl;
            return protocol::MessageEncoder::encodeOrderRejectZMQ(reject);
        }
    }

    std::vector<uint8_t> handleCancelOrder(const uint8_t* payload, std::size_t len) {
        protocol::WireCancelOrder wire = protocol::MessageParser::parseCancelOrder(payload, len);
        
        std::cout << "[Handler] CancelOrder: id=" << wire.order_id << std::endl;

        exchange::OrderResult result = engine_.cancel_order(wire.order_id);

        if (result == exchange::OrderResult::SUCCESS) {
            protocol::CancelAck ack{wire.order_id};
            std::cout << "[Handler] Cancel ACK" << std::endl;
            return protocol::MessageEncoder::encodeCancelAckZMQ(ack);
        } else {
            protocol::CancelReject reject{wire.order_id, result};
            std::cout << "[Handler] Cancel REJECT" << std::endl;
            return protocol::MessageEncoder::encodeCancelRejectZMQ(reject);
        }
    }

    exchange::MatchingEngine engine_;
};

// -------------------------------------------------------------------
// Main
// -------------------------------------------------------------------

int main(int argc, char* argv[]) {
    std::string symbol = "AAPL";
    std::string bind_addr = "tcp://*:5555";

    // Parse args
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg.find("--symbol=") == 0) {
            symbol = arg.substr(9);
        } else if (arg.find("--bind=") == 0) {
            bind_addr = arg.substr(7);
        }
    }

    std::cout << "========================================" << std::endl;
    std::cout << "  Matching Engine (ZMQ)" << std::endl;
    std::cout << "  Symbol: " << symbol << std::endl;
    std::cout << "  Bind:   " << bind_addr << std::endl;
    std::cout << "========================================" << std::endl;

    // Signal handling for graceful shutdown
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    // Create ZMQ context and REP socket
    zmq::context_t ctx(1);
    zmq::socket_t socket(ctx, zmq::socket_type::rep);
    
    try {
        socket.bind(bind_addr);
    } catch (const zmq::error_t& e) {
        std::cerr << "Failed to bind: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "[Main] Listening..." << std::endl;

    MessageHandler handler;

    // Main loop
    while (g_running) {
        zmq::message_t request;
        
        // Receive (blocks until message arrives)
        // ZMQ handles framing - we get complete messages
        zmq::recv_result_t result = socket.recv(request, zmq::recv_flags::none);
        if (!result) {
            continue;
        }

        std::cout << "[Main] Received " << request.size() << " bytes" << std::endl;

        // Process message
        auto* data = static_cast<uint8_t*>(request.data());
        std::vector<uint8_t> response = handler.handleMessage(data, request.size());

        // Must always reply in REQ-REP pattern
        if (!response.empty()) {
            zmq::message_t reply(response.data(), response.size());
            socket.send(reply, zmq::send_flags::none);
        } else {
            zmq::message_t empty;
            socket.send(empty, zmq::send_flags::none);
        }
    }

    std::cout << "[Main] Shutting down..." << std::endl;
    return 0;
}