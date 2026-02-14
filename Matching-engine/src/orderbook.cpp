
#include "exchange/orderbook.hpp"
namespace exchange
{
    OrderResult OrderBook::add_order(const Order& order)
    {
        if(order.quantity == 0)
        {
            return OrderResult::INVALID_QUANTITY;
        }
        if(order.type == OrderType::LIMIT && order.price <= 0)
        {
            return OrderResult::INVALID_PRICE;
        }
        if(order_index_.find(order.order_id) != order_index_.end())
        {
            return OrderResult::DUPLICATE_ORDER_ID;
        }
        if(order.type == OrderType::MARKET)
        {
            return OrderResult::NO_LIQUIDITY;
        }
        if(order.side == Side::BID){
            auto& level = bids_[order.price];
            if(level.price == 0){
                level.price = order.price;
            }
            level.orders.push_back(order);
            level.total_quantity += order.quantity;
            level.order_count +=1;

            OrderLocation loc;
            loc.price = order.price;
            loc.side = Side::BID;
            loc.order_iter = std::prev(level.orders.end());
            order_index_[order.order_id] = loc;
            
        }
        else{
            auto& level = asks_[order.price];
            if(level.price == 0){
                level.price = order.price;
            }
            level.orders.push_back(order);
            level.total_quantity += order.quantity;
            level.order_count +=1;
            auto order_iter = std::prev(level.orders.end());
            order_index_[order.order_id] = OrderLocation{Side::ASK, order.price, order_iter};
        }
        return OrderResult::SUCCESS;


    }

    OrderResult OrderBook::cancel_order(uint64_t order_id)
    {
        auto it = order_index_.find(order_id);
        if(it == order_index_.end())
        {
            return OrderResult::ORDER_NOT_FOUND;
        }
        const OrderLocation& loc = it->second;
        if(loc.side == Side::BID){
            auto level =   bids_.find(loc.price);
            if(level != bids_.end()){
                level->second.total_quantity -= loc.order_iter->quantity;
                level->second.orders.erase(loc.order_iter);
                level->second.order_count -=1;
                if(level->second.orders.empty()){
                    // No more orders at this level , delete the price level
                    bids_.erase(level);
                }
            }
        }else {
        auto level_it = asks_.find(loc.price);
        if (level_it != asks_.end()) {
            PriceLevel& level = level_it->second;
            level.total_quantity -= loc.order_iter->quantity;
            level.order_count--;
            level.orders.erase(loc.order_iter);
            
            if (level.orders.empty()) {
                asks_.erase(level_it);
            }
        }
        }
        order_index_.erase(it);
        return OrderResult::SUCCESS;
    }
    OrderResult OrderBook::modify_order(uint64_t order_id, uint32_t new_quantity)
    {
        auto it = order_index_.find(order_id);
        if(it == order_index_.end())
        {
            return OrderResult::ORDER_NOT_FOUND;
        }
        OrderLocation& loc = it->second;
        if(new_quantity == 0)
        {
            return cancel_order(order_id);
        }
        if(loc.side == Side::BID){
            auto level_it = bids_.find(loc.price);
            if(level_it != bids_.end()){
                PriceLevel& level = level_it->second;
                uint32_t old_quantity = loc.order_iter->quantity;
                if(new_quantity >= old_quantity)
                {
                    return OrderResult::INVALID_QUANTITY;
                }
                loc.order_iter->quantity = new_quantity;
                level.total_quantity = level.total_quantity - (old_quantity - new_quantity);
            }
        }else {
            auto level_it = asks_.find(loc.price);
            if(level_it != asks_.end()){
                PriceLevel& level = level_it->second;
                uint32_t old_quantity = loc.order_iter->quantity;
                if(new_quantity >= old_quantity)
                {
                    return OrderResult::INVALID_QUANTITY;
                }
                loc.order_iter->quantity = new_quantity;
                level.total_quantity = level.total_quantity - (old_quantity - new_quantity);
            }
        }
        return OrderResult::SUCCESS;
    }
std::optional<int64_t> OrderBook::best_bid_price() const
    {
        if(bids_.empty())
        {
            return std::nullopt;
        }
        return bids_.begin()->first;
    }

    std::optional<int64_t> OrderBook::best_ask_price() const
    {
        if(asks_.empty())
        {
            return std::nullopt;
        }
        return asks_.begin()->first;
    }

    uint32_t OrderBook::best_bid_quantity() const
    {
        if(bids_.empty())
        {
            return 0;
        }
        return bids_.begin()->second.total_quantity;
    }

    uint32_t OrderBook::best_ask_quantity() const
    {
        if(asks_.empty())
        {
            return 0;
        }
        return asks_.begin()->second.total_quantity;
    }

    PriceLevel* OrderBook::best_level(Side side) {
    if (side == Side::BID) {
        if (bids_.empty()) return nullptr;
        return &bids_.begin()->second;
    } else {
        if (asks_.empty()) return nullptr;
        return &asks_.begin()->second;
    }
}

    std::optional<int64_t> OrderBook::spread() const
    {
        auto best_bid = best_bid_price();
        auto best_ask = best_ask_price();
        if(!best_bid || !best_ask)
        {
            return std::nullopt;
        }
        return *best_ask - *best_bid;
    }
    bool OrderBook::has_order(uint64_t order_id) const {
    return order_index_.find(order_id) != order_index_.end();
}

const Order* OrderBook::get_order(uint64_t order_id) const {
    auto it = order_index_.find(order_id);
    if (it == order_index_.end()) return nullptr;
    return &(*it->second.order_iter);
}
    const PriceLevel* OrderBook::get_price_level(Side side, int64_t price) const {
    if (side == Side::BID) {
        auto it = bids_.find(price);
        return (it != bids_.end()) ? &it->second : nullptr;
    } else {
        auto it = asks_.find(price);
        return (it != asks_.end()) ? &it->second : nullptr;
    }
}
    OrderResult OrderBook :: update_order_quantity(Side side , int64_t price , uint64_t order_id ,uint32_t old_qty,uint32_t new_quantity)
    {
       auto it = order_index_.find(order_id);
        if(it == order_index_.end())
        {
            return OrderResult::ORDER_NOT_FOUND;
        }
        if(side == Side::BID){
            auto level_it = bids_.find(price);
            if(level_it != bids_.end()){
                PriceLevel& level = level_it->second;
                level.total_quantity = level.total_quantity - (old_qty - new_quantity);
            }
        }else {
            auto level_it = asks_.find(price);
            if(level_it != asks_.end()){
                PriceLevel& level = level_it->second;
                level.total_quantity = level.total_quantity - (old_qty - new_quantity);
            }
        }
        return OrderResult::SUCCESS;
       
    }
    void OrderBook::remove_front_order(Side side, int64_t price) {
    if (side == Side::BID) {
        auto level_it = bids_.find(price);
        if (level_it == bids_.end() || level_it->second.orders.empty()) return;

        PriceLevel& level = level_it->second;
        Order& front = level.orders.front();

        order_index_.erase(front.order_id);
        level.total_quantity -= front.quantity;
        level.order_count--;
        level.orders.pop_front();

        if (level.orders.empty()) bids_.erase(level_it);
    } else {
        auto level_it = asks_.find(price);
        if (level_it == asks_.end() || level_it->second.orders.empty()) return;

        PriceLevel& level = level_it->second;
        Order& front = level.orders.front();

        order_index_.erase(front.order_id);
        level.total_quantity -= front.quantity;
        level.order_count--;
        level.orders.pop_front();

        if (level.orders.empty()) asks_.erase(level_it);
    }
}
    
} // namespace exchange
