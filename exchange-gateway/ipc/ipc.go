// ipc/client.go
// Unix domain socket client with length-prefix framing
//
// This handles:
// - Connection management
// - Message framing (length prefix)
// - Sending orders to C++ engine
// - Receiving responses
//
// Threading model:
// - One goroutine for reading responses
// - Sends are synchronous (with mutex protection)
// - Responses are dispatched via callback or channel

package ipc

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"sync"
	"time"

	"exchange-gateway/protocol"
)

const (
	DefaultSocketPath = "/tmp/matching-engine.sock"
	ReadBufferSize    = 4096
	WriteTimeout      = 5 * time.Second
	ConnectTimeout    = 10 * time.Second
)

type ResponseHandler func(msg interface{})

type Client struct {
	socket    string
	conn      net.Conn
	mu        sync.Mutex    // protects conn for writes
	done      chan struct{} // for shutdown
	connected bool
	handler   ResponseHandler
}

func NewClient(socketPath string, handler ResponseHandler) *Client {
	if socketPath == "" {
		socketPath = DefaultSocketPath
	}
	return &Client{
		socket:  socketPath,
		done:    make(chan struct{}),
		handler: handler,
	}
}

func (c *Client) Connect() error {
	c.mu.Lock()
	defer c.mu.Unlock()
	conn, err := net.DialTimeout("unix", c.socket, ConnectTimeout)
	if err != nil {
		return fmt.Errorf("failed to connect to socket %s: %w", c.socket, err)
	}
	c.conn = conn
	c.connected = true
	go c.readLoop()
	log.Printf("Connected to matching engine at %s", c.socket)
	return nil
}
func (c *Client) Close() error {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.conn != nil {
		c.conn.Close()
	}
	close(c.done)
	return nil
}
func (c *Client) readLoop() {
	header := make([]byte, 4)

	for {
		select {
		case <-c.done:
			log.Println("Shutting down read loop")
			return
		default:
			// Read header``
		}
		_, err := io.ReadFull(c.conn, header)
		if err != nil {
			log.Printf("Error reading header: %v", err)
			continue
		}
		payloadLen := binary.BigEndian.Uint32(header)
		if payloadLen == 0 || payloadLen > ReadBufferSize {
			log.Println("Received empty payload")
			continue
		}
		// type + actual payload
		payload := make([]byte, payloadLen)

		_, err = io.ReadFull(c.conn, payload)
		if err != nil {
			log.Printf("Error reading payload: %v", err)
			continue
		}
		msg, err := protocol.ParseMessage(payload)
		if err != nil {
			log.Printf("Error parsing message: %v", err)
			continue
		}
		// Dispatch to handler
		if c.handler != nil {
			c.handler(msg)
		}
	}

}
func (c *Client) Isconnected() bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.connected
}

func (c *Client) sendRaw(payload []byte) error {
	c.mu.Lock()
	defer c.mu.Unlock()

	if !c.connected {
		return errors.New("not connected to matching engine")
	}
	if err := c.conn.SetWriteDeadline(time.Now().Add(WriteTimeout)); err != nil {
		return fmt.Errorf("write timeout: %w", err)
	}
	n, err := c.conn.Write(payload)
	if err != nil {
		return fmt.Errorf("failed to write to socket: %w", err)
	}
	if n != len(payload) {
		return fmt.Errorf("partial write: wrote %d of %d bytes", n, len(payload))
	}
	log.Printf("Sent %d bytes to matching engine", n)
	return nil

}

func (c *Client) sendOrder(order *protocol.NewOrder) error {
	encoded := protocol.EncodeNewOrder(order)
	return c.sendRaw(encoded)
}

func (c *Client) SendCancel(cancel *protocol.CancelOrder) error {
	data := protocol.EncodeCancelOrder(cancel)
	return c.sendRaw(data)
}

type SyncClinet struct {
	*Client
	pending  map[uint64]chan interface{}
	response chan interface{}
	mu       sync.Mutex
}

func NewSyncClient(socketPath string) *SyncClinet {
	sc := &SyncClinet{
		pending:  make(map[uint64]chan interface{}),
		response: make(chan interface{}, 100),
	}
	sc.Client = NewClient(socketPath, sc.handleResponse)
	return sc

}

func (sc *SyncClinet) handleResponse(msg interface{}) {
	var orderID uint64

	switch m := msg.(type) {
	// switch to the msg struct you defined in protocol.go
	case *protocol.OrderAck:
		orderID = m.OrderID
	case *protocol.OrderReject:
		orderID = m.OrderID
	case *protocol.Trade:
		orderID = m.OrderID
	case *protocol.CancelAck:
		orderID = m.OrderID
	case *protocol.CancelReject:
		orderID = m.OrderID
	default:
		log.Printf("[IPC] Unknown response type: %T", msg)
		return
	}
	sc.mu.Lock()
	ch, ok := sc.pending[orderID]
	if ok {
		delete(sc.pending, orderID)
	}
	sc.mu.Unlock()
	if ok {
		ch <- msg
	} else {
		select {
		// store in a unviersal response channel
		case sc.response <- msg:
		default:
			log.Printf("[IPC] Response channel full for OrderID %d", orderID)
		}
	}

}

func (sc *SyncClinet) SendOrderSync(order *protocol.NewOrder, timeout time.Duration) (interface{}, error) {
	// create a response channel for this order
	ch := make(chan interface{}, 1)
	sc.mu.Lock()
	sc.pending[order.OrderID] = ch
	sc.mu.Unlock()

	err := sc.sendOrder(order)
	if err != nil {
		return nil, err
	}

	select {
	// when a response is received for this order ID, return it
	case resp := <-ch:
		return resp, nil
	case <-time.After(timeout):
		sc.mu.Lock()
		delete(sc.pending, order.OrderID)
		sc.mu.Unlock()
		return nil, errors.New("timeout waiting for response")
	}
}
