package main

import (
	"exchange-gateway/controller"
	"exchange-gateway/routes"
	"log"

	"github.com/gin-gonic/gin"
)

func main() {
	// Initialize gateway and establish socket connection
	if err := controller.InitGateway("/tmp/matching-engine.sock"); err != nil {
		log.Fatalf("Failed to initialize gateway: %v", err)
	}

	router := gin.Default()
	routes.UserRoutes(router)

	// Start server
	if err := router.Run(":8080"); err != nil {
		log.Fatalf("Failed to start server: %v", err)
	}
}
