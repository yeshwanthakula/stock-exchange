
#include "exchange/Matchingengine.hpp"
#include <vector>
namespace exchange {


    MatchResult MatchingEngine :: submit_order(const Order& order){
        MatchResult result;
        result.filled_quantity = 0;
        result.remaining_quantity = order.quantity;
        result.rested = false;
        result.resting_order_id = 0;
        //check if the order is there and then add it to the book if market omit , if limit rest it to the book
        if (order.quantity == 0) {
        result.status = OrderResult::INVALID_QUANTITY;
        return result;
    }
    
    if (order.type == OrderType::LIMIT && order.price <= 0) {
        result.status = OrderResult::INVALID_PRICE;
        return result;
    }
    
    if (order_book_.has_order(order.order_id)) {
        result.status = OrderResult::DUPLICATE_ORDER_ID;
        return result;
    }
    Order workingorder = order; // make a copy to modify
    std::vector<Trade> trades = match_order(workingorder);
    result.trades = trades;
    result.filled_quantity = order.quantity - workingorder.quantity;
    result.remaining_quantity = workingorder.quantity;
    if (workingorder.quantity > 0) {
        if (order.type == OrderType::LIMIT) {
            OrderResult add_result = order_book_.add_order(workingorder);
            if (add_result == OrderResult::SUCCESS) {
                result.rested = true;
                result.resting_order_id = workingorder.order_id;
                result.status = OrderResult::SUCCESS;
            } 
        } 
        }else {
            if(result.filled_quantity == 0){
                // market orders dont go to order book and if there is no liquidity report it 
            result.status = OrderResult::NO_LIQUIDITY;}
        }
       
        
        return result;
    }

    std::vector<Trade> MatchingEngine :: match_order(Order& incoming_order){
      std::vector<Trade> trades;

      Side opposite = (incoming_order.side == Side::BID) ? Side::ASK : Side::BID;
      while(incoming_order.quantity >0){
            PriceLevel* best_level = order_book_.best_level(opposite);
            if(best_level == nullptr){
                break; // no more liquidity
            }
            Order& resting_order = best_level->orders.front();
            if(!can_match(incoming_order , resting_order)){
                break; // prices do not cross
            }
            Trade trade = execute_match(incoming_order , resting_order);
            trades.push_back(trade);
            trade_count_++;
            total_volume_ += trade.quantity;
            // Remove resting order if fully filled
            if(resting_order.is_filled()){
                order_book_.remove_front_order(opposite , best_level->price);}
            else{
                // Update the order in the book
                order_book_.update_order_quantity(resting_order.side, resting_order.price,
                                        resting_order.order_id, resting_order.quantity + trade.quantity, resting_order.quantity);

            }

          }
          return trades;
      }


    

    bool MatchingEngine :: can_match(const Order& incoming, const Order& resting) const{
        if(incoming.type == OrderType::MARKET ){
            // market order can always match
            return true;
        }
        if(incoming.side == Side::BID && resting.side == Side::ASK){
            // if i am biding , i need low price
            return incoming.price >= resting.price;
        }else if(incoming.side == Side::ASK && resting.side == Side::BID){
            return incoming.price <= resting.price;
        }
        return false;
    }
    OrderResult MatchingEngine::cancel_order(uint64_t order_id) {
    return order_book_.cancel_order(order_id);
}

    Trade MatchingEngine :: execute_match(Order& incoming, Order& resting){
        // Trade happens at resting order price when match executed
        uint32_t fill_qty = std::min(incoming.quantity , resting.quantity);
        uint64_t timestamp = std::max(incoming.timestamp , resting.timestamp);
        Trade trade;
        trade.trade_id = next_trade_id_++;
        trade.timestamp = timestamp;
        trade.quantity = fill_qty;
        trade.price = resting.price; // price is determined by resting order
        if(incoming.side == Side::BID){
            trade.bid_order_id = incoming.order_id;
            trade.ask_order_id = resting.order_id;
        }else{
            trade.bid_order_id = resting.order_id;
            trade.ask_order_id = incoming.order_id;
        }
        incoming.fill(fill_qty);
        resting.fill(fill_qty);
        // update stats
        trade_count_++;
        total_volume_ += fill_qty;
        return trade;
    }


}