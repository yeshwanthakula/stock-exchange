package model

// ---------------------------------------------------------
// . Constants & Enums
// Systems Engineering Note: Using constants prevents "magic strings"
// and makes refactoring easier.
// ---------------------------------------------------------

type OrderSide string
type OrderType string

const (
	SideBuy  OrderSide = "buy"
	SideSell OrderSide = "sell"

	TypeMarket OrderType = "market"
	TypeLimit  OrderType = "limit"
)

// ---------------------------------------------------------
//  Data Transfer Objects (DTOs)
// This struct maps exactly to the incoming JSON.
// We use binding tags (`binding:"required"`) to let Gin handle
// standard validation for us.
// ---------------------------------------------------------

type OrderRequest struct {
	OrderID uint64 `json:"order_id" binding:"required,gt=0"`
	Company string `json:"company" binding:"required,alphanum,uppercase"`

	Side OrderSide `json:"side" binding:"required,oneof=buy sell"`

	// Validation ensures only "limit" or "market" are accepted
	Type OrderType `json:"type" binding:"required,oneof=market limit"`

	Price    float64 `json:"price" binding:"required,gt=0"`
	Quantity float64 `json:"quantity" binding:"required,gt=0"`
}

type CancelOrderRequest struct {
	Company string `json:"company" binding:"required,alphanum,uppercase"`
	OrderID uint64 `json:"order_id" binding:"required,gt=0"`
}

type OrderResponse struct {
	OrderID uint64 `json:"order_id"`
	Status  string `json:"status"`
	Message string `json:"message,omitempty"`
}

type HealthResponse struct {
	Status          string `json:"status"`
	EngineConnected bool   `json:"engine_connected"`
}
