#include "trading/trades.h"
#include "trading/TradeLogger.h"
#include "config.h"
#include "io/file_handler.h"
#include <iostream>
#include <fstream>
#include <algorithm>


//TradeObserver setup to access some methods from simulator
TradeObserver* observer_ = nullptr;
void set_trade_observer(TradeObserver* observer) {
    observer_ = observer;
}

float calculate_spread(Order& buy_order, Order& sell_order) {
    return int_to_float_price(buy_order.getPrice() - sell_order.getPrice());
}

// Gets the best resting order from the opposing book as a shared_ptr (live reference)
std::shared_ptr<Order> get_best_resting_order(Orderbook& book, int price, bool is_buy) {
    (void)is_buy;
    auto orders = book.get_orders_at_price(price);
    if (!orders) return nullptr;
    while (!orders->empty()) {
        auto order = orders->front();
        if (order && order->getStatus() == OrderStatus::Active) {
            return order;
        }
        book.removeOrder(*order);
        orders = book.get_orders_at_price(price);
        if (!orders) return nullptr;
    }
    return nullptr;
}

// Handles spread calculation and logging — common to all three scenarios
void process_trade(Order& incoming, std::shared_ptr<Order> resting, float exec_price, int traded_qty) {
    float spread;
    if(incoming.getTradeType() == OrderType::Buy){
        spread = calculate_spread(incoming, *resting);
        log_trade(incoming, *resting, exec_price, spread, traded_qty);
    }
    else if(incoming.getTradeType() == OrderType::Sell){
        spread = calculate_spread(*resting, incoming);
        log_trade(*resting, incoming, exec_price, spread, traded_qty, OrderType::Sell);
    }
    else{
        std::cout << "Error: Problem in process_trade and handling trade types" << std::endl;
    }
    
} 

//Tries to match an order; returns true only if fully filled (remaining qty == 0)
bool match_orders(Order& order, Orderbook& buy, Orderbook& sell) {
    OrderType trade_type = order.getTradeType();
    int order_price = order.getPrice();

    if (trade_type == OrderType::Buy) {
        while (!sell.is_empty() && order.getQty() > 0) {
            auto lowest_sell_opt = sell.best_ask_price();
            if (!lowest_sell_opt.has_value()) break;
            int lowest_sell_price = *lowest_sell_opt;
            if (lowest_sell_price > order_price) break;

            auto resting = get_best_resting_order(sell, lowest_sell_price, false);
            if (!resting) continue;

            int incoming_qty = order.getQty();
            int resting_qty = resting->getQty();
            int traded_qty = std::min(incoming_qty, resting_qty);
            float exec_price = int_to_float_price(lowest_sell_price);

            if (incoming_qty < resting_qty) {
                // Scenario 2: incoming fully filled, resting stays with reduced qty
                process_trade(order, resting, exec_price, traded_qty);
                resting->changeQty(-traded_qty);
                order.changeQty(-traded_qty);
                break;
            } else if (incoming_qty > resting_qty) {
                // Scenario 1: resting fully filled, loop continues
                process_trade(order, resting, exec_price, traded_qty);
                resting->fill_order();
                sell.removeOrder(*resting);
                order.changeQty(-traded_qty);
                // continue loop
            } else {
                // Scenario 3: both fully filled
                process_trade(order, resting, exec_price, traded_qty);
                resting->fill_order();
                sell.removeOrder(*resting);
                order.changeQty(-traded_qty);
                break;
            }
        }
    }

    if (trade_type == OrderType::Sell) {
        while (!buy.is_empty() && order.getQty() > 0) {
            auto highest_buy_opt = buy.best_bid_price();
            if (!highest_buy_opt.has_value()) break;
            int highest_buy_price = *highest_buy_opt;
            if (highest_buy_price < order_price) break;

            auto resting = get_best_resting_order(buy, highest_buy_price, true);
            if (!resting) continue;

            int incoming_qty = order.getQty();
            int resting_qty = resting->getQty();
            int traded_qty = std::min(incoming_qty, resting_qty);
            float exec_price = int_to_float_price(highest_buy_price);

            if (incoming_qty < resting_qty) {
                process_trade(order, resting, exec_price, traded_qty);
                resting->changeQty(-traded_qty);
                order.changeQty(-traded_qty);
                break;
            } else if (incoming_qty > resting_qty) {
                process_trade(order, resting, exec_price, traded_qty);
                resting->fill_order();
                buy.removeOrder(*resting);
                order.changeQty(-traded_qty);
            } else {
                process_trade(order, resting, exec_price, traded_qty);
                resting->fill_order();
                buy.removeOrder(*resting);
                order.changeQty(-traded_qty);
                break;
            }
        }
    }

    return order.getQty() == 0;
}

//Sets up the volume and trade logs
void prepare_file(void) { 
    TradeLogger::instance().init("trade_log.csv");

    std::ofstream log_volume_file("volume_log.csv", std::ios::trunc);
    if (log_volume_file.is_open()) {
        log_volume_file << "Time, Volume" << std::endl;
        log_volume_file.close();
    } else {
        std::cout << "Unable to initialize volume log file." << std::endl;
    }

    prepare_extra_logs();
}

//Is called after any two trades match. Calls method in simulator to handle resource allocation, and then trade logger to log the trade
//trade_type param is Buy by default
void log_trade(Order& buyer, Order& seller, float price, float spread, int qty, OrderType trade_type) { 
    if(observer_){
        observer_->on_trade_agent_state(buyer, seller, price, spread, qty);
    }
    else{
        std::cout << "No trade observer set. Unable to update agent states." << std::endl;
    }

    int trade_time = std::max(buyer.getTimePlaced(), seller.getTimePlaced());
    TradeLogger::instance().log(buyer.getId(), seller.getId(), price, spread, qty, trade_type, trade_time);
}


//Called through simulator and handles buy orders
bool buy_trade(Order &order, Orderbook &buy, Orderbook &sell, TradeObserver& observer) {
    //If trade not matched add to orderbook
    if (!match_orders(order, buy, sell)) {
        std::shared_ptr<Order> order_ptr = buy.addOrder(order);
        if(observer_){
        observer_->update_time_order_index(order_ptr);
        }
        else{
            std::cout << "No trade observer set. Unable to update agent states." << std::endl;
        }
        return false;
    }
    return true;
}

//Called through simulator and handles sell orders
bool sell_trade(Order &order, Orderbook &buy, Orderbook &sell, TradeObserver& observer) {
    //If trade not matched add to orderbook
    if (!match_orders(order, buy, sell)) {
        std::shared_ptr<Order> order_ptr = sell.addOrder(order);
        if(observer_){
        observer_->update_time_order_index(order_ptr);
        }
        else{
            std::cout << "No trade observer set. Unable to update agent states." << std::endl;
        }
        return false;
    }
    return true;
}

//Scans orderbook in each tick to match resting orders after all orders of the tick have come in 
void sweep_book(Orderbook& buy, Orderbook& sell, TradeObserver& observer) {
    while (!buy.is_empty() && !sell.is_empty()) {
        auto highest_buy_opt = buy.best_bid_price();
        auto lowest_sell_opt = sell.best_ask_price();
        if (!highest_buy_opt.has_value() || !lowest_sell_opt.has_value()) {
            break;
        }
        int highest_buy_price = *highest_buy_opt;
        int lowest_sell_price = *lowest_sell_opt;

        if (highest_buy_price >= lowest_sell_price) {
            
            auto buy_orders = buy.get_orders_at_price(highest_buy_price);
            auto sell_orders = sell.get_orders_at_price(lowest_sell_price);
            if (!buy_orders || buy_orders->empty()) break;
            if (!sell_orders || sell_orders->empty()) break;
            auto buy_order = buy_orders->front();
            if(buy_order->getStatus() != OrderStatus::Active){
                buy.removeOrder(*buy_order);
                continue;
            }
            auto sell_order = sell_orders->front();
            if(sell_order->getStatus() != OrderStatus::Active){
                sell.removeOrder(*sell_order);
                continue;
            }
            int buy_qty = buy_order->getQty();
            int sell_qty = sell_order->getQty();
            int book_traded_qty = std::min(buy_qty, sell_qty);
            float traded_price = int_to_float_price((highest_buy_price + lowest_sell_price) / 2);
            float spread = calculate_spread(*buy_order, *sell_order); 

            //OrderType in sweep_book will remain as Buy for now
            if(buy_qty > sell_qty){
                sell_order->fill_order();
                sell.removeOrder(*sell_order);
                buy_order->changeQty(-book_traded_qty);
                log_trade(*buy_order, *sell_order, traded_price, spread, book_traded_qty); 
                continue;
            } else if (buy_qty < sell_qty){
                buy_order->fill_order();
                buy.removeOrder(*buy_order);
                sell_order->changeQty(-book_traded_qty);
                log_trade(*buy_order, *sell_order, traded_price, spread, book_traded_qty); 
                continue;
            }
            else{
                sell_order->fill_order();
                buy_order->fill_order();
                buy.removeOrder(*buy_order);
                sell.removeOrder(*sell_order);
                log_trade(*buy_order, *sell_order, traded_price, spread, book_traded_qty);
            }
            
        } else {
            break;
        }
    }
   
}



