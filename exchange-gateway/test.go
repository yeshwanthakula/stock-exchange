// test_client.go
// End-to-end test for matching engine IPC communication
//
// This tests:
// 1. Connection to Unix domain socket
// 2. Sending NewOrder messages
// 3. Receiving OrderAck/OrderReject responses
// 4. Trade execution and notifications
// 5. Cancel order flow
//
// Run: go run test_client.go

package main

import (
	"encoding/binary"
	"fmt"
	"io"
	"log"
	"net"
	"time"
)

// -------------------------------------------------------------------
// Protocol Constants (must match C++ and Go protocol files)
// -------------------------------------------------------------------

const (
	SocketPath = "/tmp/matching-engine.sock"
	SymbolSize = 8
	HeaderSize = 5

	// Message types
	MsgNewOrder     uint8 = 0x01
	MsgCancelOrder  uint8 = 0x02
	MsgOrderAck     uint8 = 0x03
	MsgOrderReject  uint8 = 0x04
	MsgTrade        uint8 = 0x05
	MsgCancelAck    uint8 = 0x06
	MsgCancelReject uint8 = 0x07

	// Side (0-indexed to match C++ types.hpp)
	SideBid uint8 = 0 // Buy
	SideAsk uint8 = 1 // Sell

	// Order types (0-indexed)
	OrderTypeLimit  uint8 = 0
	OrderTypeMarket uint8 = 1
)

// -------------------------------------------------------------------
// Message Encoding
// -------------------------------------------------------------------

func encodeNewOrder(orderID uint64, symbol string, side uint8, price int64, qty int64, orderType uint8) []byte {
	// Total: header(5) + payload(34) = 39 bytes
	buf := make([]byte, 39)

	// Header: length = 35 (1 byte type + 34 bytes payload)
	binary.BigEndian.PutUint32(buf[0:4], 35)
	buf[4] = MsgNewOrder

	// Payload starts at offset 5
	offset := 5

	// order_id (8 bytes)
	binary.BigEndian.PutUint64(buf[offset:], orderID)
	offset += 8

	// symbol (8 bytes, padded with zeros)
	var symbolBuf [SymbolSize]byte
	copy(symbolBuf[:], symbol)
	copy(buf[offset:], symbolBuf[:])
	offset += SymbolSize

	// side (1 byte)
	buf[offset] = side
	offset += 1

	// price (8 bytes)
	binary.BigEndian.PutUint64(buf[offset:], uint64(price))
	offset += 8

	// quantity (8 bytes)
	binary.BigEndian.PutUint64(buf[offset:], uint64(qty))
	offset += 8

	// order_type (1 byte)
	buf[offset] = orderType

	return buf
}

func encodeCancelOrder(orderID uint64, symbol string) []byte {
	// Total: header(5) + payload(16) = 21 bytes
	buf := make([]byte, 21)

	// Header: length = 17 (1 byte type + 16 bytes payload)
	binary.BigEndian.PutUint32(buf[0:4], 17)
	buf[4] = MsgCancelOrder

	// Payload
	offset := 5
	binary.BigEndian.PutUint64(buf[offset:], orderID)
	offset += 8

	var symbolBuf [SymbolSize]byte
	copy(symbolBuf[:], symbol)
	copy(buf[offset:], symbolBuf[:])

	return buf
}

// -------------------------------------------------------------------
// Message Reading
// -------------------------------------------------------------------

func readMessage(conn net.Conn) (uint8, []byte, error) {
	// Read 4-byte length header
	header := make([]byte, 4)
	if _, err := io.ReadFull(conn, header); err != nil {
		return 0, nil, fmt.Errorf("reading header: %w", err)
	}

	length := binary.BigEndian.Uint32(header)
	if length == 0 || length > 4096 {
		return 0, nil, fmt.Errorf("invalid length: %d", length)
	}

	// Read payload (includes type byte)
	payload := make([]byte, length)
	if _, err := io.ReadFull(conn, payload); err != nil {
		return 0, nil, fmt.Errorf("reading payload: %w", err)
	}

	msgType := payload[0]
	data := payload[1:]

	return msgType, data, nil
}

// -------------------------------------------------------------------
// Response Parsing
// -------------------------------------------------------------------

func parseOrderAck(data []byte) uint64 {
	return binary.BigEndian.Uint64(data[0:8])
}

func parseOrderReject(data []byte) (uint64, uint8) {
	orderID := binary.BigEndian.Uint64(data[0:8])
	reason := data[8]
	return orderID, reason
}

func parseTrade(data []byte) (orderID uint64, symbol string, side uint8, price int64, qty int64, ts int64) {
	offset := 0
	orderID = binary.BigEndian.Uint64(data[offset:])
	offset += 8

	var symBuf [SymbolSize]byte
	copy(symBuf[:], data[offset:offset+SymbolSize])
	// Trim null bytes
	n := 0
	for n < SymbolSize && symBuf[n] != 0 {
		n++
	}
	symbol = string(symBuf[:n])
	offset += SymbolSize

	side = data[offset]
	offset += 1

	price = int64(binary.BigEndian.Uint64(data[offset:]))
	offset += 8

	qty = int64(binary.BigEndian.Uint64(data[offset:]))
	offset += 8

	ts = int64(binary.BigEndian.Uint64(data[offset:]))

	return
}

func parseCancelAck(data []byte) uint64 {
	return binary.BigEndian.Uint64(data[0:8])
}

func parseCancelReject(data []byte) (uint64, uint8) {
	orderID := binary.BigEndian.Uint64(data[0:8])
	reason := data[8]
	return orderID, reason
}

// -------------------------------------------------------------------
// Test Helpers
// -------------------------------------------------------------------

func sideStr(s uint8) string {
	if s == SideBid {
		return "BID"
	}
	return "ASK"
}

func msgTypeStr(t uint8) string {
	switch t {
	case MsgOrderAck:
		return "OrderAck"
	case MsgOrderReject:
		return "OrderReject"
	case MsgTrade:
		return "Trade"
	case MsgCancelAck:
		return "CancelAck"
	case MsgCancelReject:
		return "CancelReject"
	default:
		return fmt.Sprintf("Unknown(0x%02X)", t)
	}
}

func rejectReasonStr(r uint8) string {
	switch r {
	case 0:
		return "SUCCESS"
	case 1:
		return "INVALID_PRICE"
	case 2:
		return "INVALID_QUANTITY"
	case 3:
		return "ORDER_NOT_FOUND"
	case 4:
		return "DUPLICATE_ORDER_ID"
	case 5:
		return "NO_LIQUIDITY"
	default:
		return fmt.Sprintf("UNKNOWN(%d)", r)
	}
}

// -------------------------------------------------------------------
// Main Test
// -------------------------------------------------------------------

func main() {
	log.Println("=== Matching Engine Test Client ===")
	log.Printf("Connecting to %s...\n", SocketPath)

	// Connect to the matching engine
	conn, err := net.DialTimeout("unix", SocketPath, 5*time.Second)
	if err != nil {
		log.Fatalf("Failed to connect: %v", err)
	}
	defer conn.Close()

	log.Println("Connected!")
	log.Println()

	// Test 1: Submit a limit buy order
	log.Println("=== Test 1: Submit limit BUY order ===")
	order1 := encodeNewOrder(
		1001,           // order_id
		"AAPL",         // symbol
		SideBid,        // side (buy)
		15000,          // price (150.00 in cents)
		100,            // quantity
		OrderTypeLimit, // limit order
	)
	log.Printf("Sending: OrderID=1001, AAPL, BUY, price=15000, qty=100, LIMIT")
	if _, err := conn.Write(order1); err != nil {
		log.Fatalf("Write error: %v", err)
	}

	// Read response
	conn.SetReadDeadline(time.Now().Add(5 * time.Second))
	msgType, data, err := readMessage(conn)
	if err != nil {
		log.Fatalf("Read error: %v", err)
	}
	log.Printf("Response: %s", msgTypeStr(msgType))
	if msgType == MsgOrderAck {
		orderID := parseOrderAck(data)
		log.Printf("  OrderAck: order_id=%d ✓", orderID)
	} else if msgType == MsgOrderReject {
		orderID, reason := parseOrderReject(data)
		log.Printf("  OrderReject: order_id=%d, reason=%s ✗", orderID, rejectReasonStr(reason))
	}
	log.Println()

	// Test 2: Submit a limit sell order that should match
	log.Println("=== Test 2: Submit limit SELL order (should match) ===")
	order2 := encodeNewOrder(
		1002,           // order_id
		"AAPL",         // symbol
		SideAsk,        // side (sell)
		14900,          // price (149.00 - below best bid, should match)
		50,             // quantity (partial fill)
		OrderTypeLimit, // limit order
	)
	log.Printf("Sending: OrderID=1002, AAPL, SELL, price=14900, qty=50, LIMIT")
	if _, err := conn.Write(order2); err != nil {
		log.Fatalf("Write error: %v", err)
	}

	// Read response(s) - might get ACK + Trade
	for i := 0; i < 3; i++ {
		conn.SetReadDeadline(time.Now().Add(2 * time.Second))
		msgType, data, err = readMessage(conn)
		if err != nil {
			if i == 0 {
				log.Fatalf("Read error: %v", err)
			}
			break // Timeout after first response is OK
		}

		log.Printf("Response %d: %s", i+1, msgTypeStr(msgType))
		switch msgType {
		case MsgOrderAck:
			orderID := parseOrderAck(data)
			log.Printf("  OrderAck: order_id=%d ✓", orderID)
		case MsgOrderReject:
			orderID, reason := parseOrderReject(data)
			log.Printf("  OrderReject: order_id=%d, reason=%s ✗", orderID, rejectReasonStr(reason))
		case MsgTrade:
			orderID, symbol, side, price, qty, ts := parseTrade(data)
			log.Printf("  Trade: order_id=%d, symbol=%s, side=%s, price=%d, qty=%d, ts=%d ✓",
				orderID, symbol, sideStr(side), price, qty, ts)
		}
	}
	log.Println()

	// Test 3: Submit order with invalid quantity
	log.Println("=== Test 3: Submit order with qty=0 (should reject) ===")
	order3 := encodeNewOrder(
		1003,
		"AAPL",
		SideBid,
		15000,
		0, // Invalid quantity
		OrderTypeLimit,
	)
	log.Printf("Sending: OrderID=1003, AAPL, BUY, price=15000, qty=0, LIMIT")
	if _, err := conn.Write(order3); err != nil {
		log.Fatalf("Write error: %v", err)
	}

	conn.SetReadDeadline(time.Now().Add(2 * time.Second))
	msgType, data, err = readMessage(conn)
	if err != nil {
		log.Fatalf("Read error: %v", err)
	}
	log.Printf("Response: %s", msgTypeStr(msgType))
	if msgType == MsgOrderReject {
		orderID, reason := parseOrderReject(data)
		log.Printf("  OrderReject: order_id=%d, reason=%s ✓ (expected)", orderID, rejectReasonStr(reason))
	}
	log.Println()

	// Test 4: Cancel the resting order
	log.Println("=== Test 4: Cancel order 1001 ===")
	cancel := encodeCancelOrder(1001, "AAPL")
	log.Printf("Sending: Cancel OrderID=1001")
	if _, err := conn.Write(cancel); err != nil {
		log.Fatalf("Write error: %v", err)
	}

	conn.SetReadDeadline(time.Now().Add(2 * time.Second))
	msgType, data, err = readMessage(conn)
	if err != nil {
		log.Fatalf("Read error: %v", err)
	}
	log.Printf("Response: %s", msgTypeStr(msgType))
	if msgType == MsgCancelAck {
		orderID := parseCancelAck(data)
		log.Printf("  CancelAck: order_id=%d ✓", orderID)
	} else if msgType == MsgCancelReject {
		orderID, reason := parseCancelReject(data)
		log.Printf("  CancelReject: order_id=%d, reason=%s", orderID, rejectReasonStr(reason))
	}
	log.Println()

	// Test 5: Try to cancel non-existent order
	log.Println("=== Test 5: Cancel non-existent order 9999 ===")
	cancelBad := encodeCancelOrder(9999, "AAPL")
	log.Printf("Sending: Cancel OrderID=9999")
	if _, err := conn.Write(cancelBad); err != nil {
		log.Fatalf("Write error: %v", err)
	}

	conn.SetReadDeadline(time.Now().Add(2 * time.Second))
	msgType, data, err = readMessage(conn)
	if err != nil {
		log.Fatalf("Read error: %v", err)
	}
	log.Printf("Response: %s", msgTypeStr(msgType))
	if msgType == MsgCancelReject {
		orderID, reason := parseCancelReject(data)
		log.Printf("  CancelReject: order_id=%d, reason=%s ✓ (expected)", orderID, rejectReasonStr(reason))
	}
	log.Println()

	log.Println("=== All tests completed ===")
}
