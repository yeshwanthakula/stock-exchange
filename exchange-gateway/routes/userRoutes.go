package routes

import (
	"exchange-gateway/controller"

	"github.com/gin-gonic/gin"
)

func UserRoutes(router *gin.Engine) {
	protected := router.Group("/api")
	{
		protected.POST("/submitOrder", controller.SubmitOrder)
		protected.POST("/cancelOrder", controller.CancelOrder)
	}

}
