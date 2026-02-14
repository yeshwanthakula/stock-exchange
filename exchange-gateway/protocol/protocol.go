// protocol/protocol.go
// Binary protocol definitions for Go <-> C++ IPC
//
// Wire Format:
// ┌──────────┬──────────┬───────────────────────────────────┐
// │  Length  │   Type   │            Payload                │
// │  4 bytes │  1 byte  │         (Length - 1) bytes        │
// │  uint32  │  uint8   │                                   │
// └──────────┴──────────┴───────────────────────────────────┘
//
// All multi-byte integers are BIG ENDIAN (network byte order)
//
// IMPORTANT: Enum values must match C++ types.hpp exactly!

package protocol

import (
	"encoding/binary"
	"errors"
	"fmt"
)

// -------------------------------------------------------------------
// Message Types (sent as first byte of payload)
// -------------------------------------------------------------------

const (
	MsgNewOrder     uint8 = 0x01
	MsgCancelOrder  uint8 = 0x02
	MsgOrderAck     uint8 = 0x03
	MsgOrderReject  uint8 = 0x04
	MsgTrade        uint8 = 0x05
	MsgCancelAck    uint8 = 0x06
	MsgCancelReject uint8 = 0x07
)

// -------------------------------------------------------------------
// Order Sides - MUST match exchange::Side in types.hpp
// -------------------------------------------------------------------

const (
	SideBid uint8 = 0 // Buy  (was SideBuy = 1)
	SideAsk uint8 = 1 // Sell (was SideSell = 2)
)

// -------------------------------------------------------------------
// Order Types - MUST match exchange::OrderType in types.hpp
// -------------------------------------------------------------------

const (
	OrderTypeLimit  uint8 = 0 // (was 1)
	OrderTypeMarket uint8 = 1 // (was 2)
)

// -------------------------------------------------------------------
// Reject Reasons - MUST match exchange::OrderResult in types.hpp
// -------------------------------------------------------------------

const (
	RejectSuccess        uint8 = 0 // Not really a reject, but for completeness
	RejectInvalidPrice   uint8 = 1
	RejectInvalidQty     uint8 = 2
	RejectOrderNotFound  uint8 = 3
	RejectDuplicateOrder uint8 = 4
	RejectNoLiquidity    uint8 = 5
)

// -------------------------------------------------------------------
// Size Constants
// -------------------------------------------------------------------

const (
	SymbolSize       = 8  // Fixed-width symbol field
	HeaderSize       = 5  // 4 bytes length + 1 byte type
	NewOrderSize     = 34 // order_id(8) + symbol(8) + side(1) + price(8) + qty(8) + type(1)
	CancelOrderSize  = 16 // order_id(8) + symbol(8)
	OrderAckSize     = 8  // order_id(8)
	OrderRejectSize  = 9  // order_id(8) + reason(1)
	TradeSize        = 41 // order_id(8) + symbol(8) + side(1) + price(8) + qty(8) + timestamp(8)
	CancelAckSize    = 8  // order_id(8)
	CancelRejectSize = 9  // order_id(8) + reason(1)
)

// -------------------------------------------------------------------
// Message Structures
// -------------------------------------------------------------------

// NewOrder is sent from Go to C++ to submit a new order
type NewOrder struct {
	OrderID   uint64           `json:"order_id"`
	Symbol    [SymbolSize]byte `json:"symbol"`
	Side      uint8            `json:"side"`       // 0=Bid(Buy), 1=Ask(Sell)
	Price     int64            `json:"price"`      // In cents
	Quantity  int64            `json:"quantity"`   // Number of shares
	OrderType uint8            `json:"order_type"` // 0=Limit, 1=Market
}

// CancelOrder is sent from Go to C++ to cancel an existing order
type CancelOrder struct {
	OrderID uint64           `json:"order_id"`
	Symbol  [SymbolSize]byte `json:"symbol"`
}

// OrderAck is sent from C++ to Go when order is accepted
type OrderAck struct {
	OrderID uint64
}

// OrderReject is sent from C++ to Go when order is rejected
type OrderReject struct {
	OrderID uint64
	Reason  uint8
}

// Trade is sent from C++ to Go when a trade executes
type Trade struct {
	OrderID   uint64
	Symbol    [SymbolSize]byte
	Side      uint8
	Price     int64
	Quantity  int64
	Timestamp int64 // Unix nanoseconds
}

// CancelAck is sent from C++ to Go when cancel succeeds
type CancelAck struct {
	OrderID uint64
}

// CancelReject is sent from C++ to Go when cancel fails
type CancelReject struct {
	OrderID uint64
	Reason  uint8
}

// -------------------------------------------------------------------
// Serialization (struct -> bytes)
// -------------------------------------------------------------------

// EncodeNewOrder serializes a NewOrder to wire format
func EncodeNewOrder(order *NewOrder) []byte {
	totalSize := HeaderSize + NewOrderSize
	buf := make([]byte, totalSize)

	// Header: length includes type byte + payload
	binary.BigEndian.PutUint32(buf[0:4], uint32(NewOrderSize+1))
	buf[4] = MsgNewOrder

	// Payload starts at offset 5
	offset := HeaderSize

	binary.BigEndian.PutUint64(buf[offset:], order.OrderID)
	offset += 8

	copy(buf[offset:offset+SymbolSize], order.Symbol[:])
	offset += SymbolSize

	buf[offset] = order.Side
	offset += 1

	binary.BigEndian.PutUint64(buf[offset:], uint64(order.Price))
	offset += 8

	binary.BigEndian.PutUint64(buf[offset:], uint64(order.Quantity))
	offset += 8

	buf[offset] = order.OrderType

	return buf
}

// EncodeCancelOrder serializes a CancelOrder to wire format
func EncodeCancelOrder(cancel *CancelOrder) []byte {
	totalSize := HeaderSize + CancelOrderSize
	buf := make([]byte, totalSize)

	// Header
	binary.BigEndian.PutUint32(buf[0:4], uint32(CancelOrderSize+1))
	buf[4] = MsgCancelOrder

	// Payload
	offset := HeaderSize

	binary.BigEndian.PutUint64(buf[offset:], cancel.OrderID)
	offset += 8

	copy(buf[offset:offset+SymbolSize], cancel.Symbol[:])

	return buf
}

// -------------------------------------------------------------------
// Deserialization (bytes -> struct)
// -------------------------------------------------------------------

// ParseMessage reads a complete message and returns the parsed struct
// Input is the payload (after length header), starting with type byte
func ParseMessage(data []byte) (interface{}, error) {
	if len(data) < 1 {
		return nil, errors.New("empty message")
	}

	msgType := data[0]
	payload := data[1:] // Skip type byte

	switch msgType {
	case MsgOrderAck:
		return parseOrderAck(payload)
	case MsgOrderReject:
		return parseOrderReject(payload)
	case MsgTrade:
		return parseTrade(payload)
	case MsgCancelAck:
		return parseCancelAck(payload)
	case MsgCancelReject:
		return parseCancelReject(payload)
	default:
		return nil, fmt.Errorf("unknown message type: 0x%02x", msgType)
	}
}

func parseOrderAck(data []byte) (*OrderAck, error) {
	if len(data) < OrderAckSize {
		return nil, fmt.Errorf("OrderAck too short: %d bytes", len(data))
	}
	return &OrderAck{
		OrderID: binary.BigEndian.Uint64(data[0:8]),
	}, nil
}

func parseOrderReject(data []byte) (*OrderReject, error) {
	if len(data) < OrderRejectSize {
		return nil, fmt.Errorf("OrderReject too short: %d bytes", len(data))
	}
	return &OrderReject{
		OrderID: binary.BigEndian.Uint64(data[0:8]),
		Reason:  data[8],
	}, nil
}

func parseTrade(data []byte) (*Trade, error) {
	if len(data) < TradeSize {
		return nil, fmt.Errorf("Trade too short: %d bytes", len(data))
	}

	trade := &Trade{}
	offset := 0

	trade.OrderID = binary.BigEndian.Uint64(data[offset:])
	offset += 8

	copy(trade.Symbol[:], data[offset:offset+SymbolSize])
	offset += SymbolSize

	trade.Side = data[offset]
	offset += 1

	trade.Price = int64(binary.BigEndian.Uint64(data[offset:]))
	offset += 8

	trade.Quantity = int64(binary.BigEndian.Uint64(data[offset:]))
	offset += 8

	trade.Timestamp = int64(binary.BigEndian.Uint64(data[offset:]))

	return trade, nil
}

func parseCancelAck(data []byte) (*CancelAck, error) {
	if len(data) < CancelAckSize {
		return nil, fmt.Errorf("CancelAck too short: %d bytes", len(data))
	}
	return &CancelAck{
		OrderID: binary.BigEndian.Uint64(data[0:8]),
	}, nil
}

func parseCancelReject(data []byte) (*CancelReject, error) {
	if len(data) < CancelRejectSize {
		return nil, fmt.Errorf("CancelReject too short: %d bytes", len(data))
	}
	return &CancelReject{
		OrderID: binary.BigEndian.Uint64(data[0:8]),
		Reason:  data[8],
	}, nil
}

// -------------------------------------------------------------------
// Helper Functions
// -------------------------------------------------------------------

// SymbolToBytes converts a string symbol to fixed-width byte array
func SymbolToBytes(symbol string) [SymbolSize]byte {
	var buf [SymbolSize]byte
	copy(buf[:], symbol)
	return buf
}

// BytesToSymbol converts fixed-width byte array to trimmed string
func BytesToSymbol(buf [SymbolSize]byte) string {
	n := 0
	for n < SymbolSize && buf[n] != 0 {
		n++
	}
	return string(buf[:n])
}

// SideString returns human-readable side
func SideString(side uint8) string {
	switch side {
	case SideBid:
		return "BID"
	case SideAsk:
		return "ASK"
	default:
		return "UNKNOWN"
	}
}

// OrderTypeString returns human-readable order type
func OrderTypeString(ot uint8) string {
	switch ot {
	case OrderTypeLimit:
		return "LIMIT"
	case OrderTypeMarket:
		return "MARKET"
	default:
		return "UNKNOWN"
	}
}

// RejectReasonString returns human-readable reject reason
func RejectReasonString(reason uint8) string {
	switch reason {
	case RejectInvalidPrice:
		return "invalid price"
	case RejectInvalidQty:
		return "invalid quantity"
	case RejectOrderNotFound:
		return "order not found"
	case RejectDuplicateOrder:
		return "duplicate order id"
	case RejectNoLiquidity:
		return "no liquidity"
	default:
		return "unknown reason"
	}
}
