package controller

import (
	"exchange-gateway/ipc"
	"exchange-gateway/protocol"
	"sync/atomic"
	"time"

	"github.com/gin-gonic/gin"
)

var orderCounter uint64

func generateOrderID() uint64 {
	//very imp , atomic is must faster and directly talks to cpu to modify the address value
	return atomic.AddUint64(&orderCounter, 1)
}

type response struct {
	orderID uint64
	msg     string
	status  string
}

type Gateway struct {
	ipcClient *ipc.SyncClinet
}

func NewGateway(socketPath string) *Gateway {
	return &Gateway{
		ipcClient: ipc.NewSyncClient(socketPath),
	}
}

func (g *Gateway) Connect() error {
	return g.ipcClient.Connect()
}

func (g *Gateway) SubmitOrder(c *gin.Context) {

	var req protocol.NewOrder
	req.OrderID = generateOrderID()

	// Bind and validate the incoming JSON to the OrderRequest struct
	if err := c.ShouldBindJSON(&req); err != nil {
		c.JSON(400, gin.H{"error": err.Error()})
		return
	}
	if !g.ipcClient.Isconnected() {
		c.JSON(500, gin.H{"error": "IPC client not connected"})
		return
	}
	msg, err := g.ipcClient.SendOrderSync(&req, 5*time.Second)
	if err != nil {
		c.JSON(500, gin.H{"error": err.Error()})
		return
	}
	switch resp := msg.(type) {
	case *protocol.OrderAck:
		c.JSON(200, gin.H{"status": "order acknowledged", "order_id": resp.OrderID})
		return
	case *protocol.OrderReject:
		c.JSON(200, gin.H{"status": "order rejected", "order_id": resp.OrderID, "reason": resp.Reason})
		return
	default:
		c.JSON(500, gin.H{"error": "unexpected response type"})
		return

	}

}

func (g *Gateway) CancelOrder(c *gin.Context) {

	var req protocol.CancelOrder

	// Bind and validate the incoming JSON to the OrderRequest struct
	if err := c.ShouldBindJSON(&req); err != nil {
		c.JSON(400, gin.H{"error": err.Error()})
		return
	}
	if !g.ipcClient.Isconnected() {
		c.JSON(500, gin.H{"error": "IPC client not connected"})
		return
	}
	err := g.ipcClient.SendCancel(&req)
	if err != nil {
		c.JSON(500, gin.H{"error": err.Error()})
		return
	}

}

// Global gateway instance and initialization error
var globalGateway *Gateway
var initError error

func InitGateway(socketPath string) error {
	globalGateway = NewGateway(socketPath)
	initError = globalGateway.Connect()
	return initError
}

// Wrapper functions for routes
func SubmitOrder(c *gin.Context) {
	if globalGateway == nil {
		c.JSON(500, gin.H{"error": "Gateway not initialized", "details": initError.Error()})
		return
	}
	if initError != nil {
		c.JSON(500, gin.H{"error": "Gateway initialization failed", "details": initError.Error()})
		return
	}
	globalGateway.SubmitOrder(c)
}

func CancelOrder(c *gin.Context) {
	if globalGateway == nil {
		c.JSON(500, gin.H{"error": "Gateway not initialized", "details": initError.Error()})
		return
	}
	if initError != nil {
		c.JSON(500, gin.H{"error": "Gateway initialization failed", "details": initError.Error()})
		return
	}
	globalGateway.CancelOrder(c)
}
