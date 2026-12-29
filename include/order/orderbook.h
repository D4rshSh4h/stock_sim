#ifndef ORDERBOOK_H
#define ORDERBOOK_H

#include "order/order.h"
#include <map>
#include <optional>
#include <list>
#include <memory>

class Orderbook {
public:
  Orderbook();
  ~Orderbook();
  
  int get_size() const;
  int total_qty() const; // sum of active resting qty across all levels
  std::shared_ptr<Order> addOrder(const Order &order);
  void removePrice(const Order &order);
  void removeOrder(const Order &order);
  void removeOrderPtr(const std::shared_ptr<Order> &order_ptr);
  bool is_empty() const;
  int find_lowest_price() const;
  int find_highest_price() const;
  std::optional<int> best_ask_price() const;
  std::optional<int> best_bid_price() const;
  std::optional<Order> get_order(int price);
  std::list<std::shared_ptr<Order>>* get_orders_at_price(int price);

private:
  std::map<int, std::list<std::shared_ptr<Order>>> orderbook;
};

#endif // ORDERBOOK_H
