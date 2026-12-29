#ifndef DECISION_ENGINE_H
#define DECISION_ENGINE_H

#include "order/order.h"
#include "config.h"
#include <optional>
#include <utility>
#include <vector>


struct AgentDecisionContext {
  int agent_id;
  float cash;
  int shares;
  float current_price;
  int current_time;
  int company_fcf;
  float interest_rate;
  int g_s;
  int n;
  std::optional<float> best_bid;
  std::optional<float> best_ask;
  float prev_price;
  float business_cycle;
  float reserve_cash;
};

class IAgentDecisionEngine {
public:
  virtual ~IAgentDecisionEngine() = default;
  virtual std::optional<Order> decide_order(const AgentDecisionContext &ctx) const = 0;
  virtual std::vector<Order> decide_orders(const AgentDecisionContext &ctx) const {
    std::vector<Order> orders;
    if (auto order = decide_order(ctx); order.has_value()) {
      orders.push_back(*order);
    }
    return orders;
  }
};

class RandomDecisionEngine final : public IAgentDecisionEngine {
public:
  std::optional<Order> decide_order(const AgentDecisionContext &ctx) const override;

private:
  bool decide2() const;
  int decide3() const;
  std::optional<Order> agent_buy(const AgentDecisionContext &ctx) const;
  std::optional<Order> agent_sell(const AgentDecisionContext &ctx) const;
};

class IVDecisionEngine final : public IAgentDecisionEngine {
  public:
    std::optional<Order> decide_order(const AgentDecisionContext &ctx) const override;
  
  private:
    float calculate_intrinsic_value(const AgentDecisionContext &ctx) const;
    float calculate_terminal_value(const AgentDecisionContext &ctx) const;
    double computeGap(double iv, float mkt_price) const;
    std::pair<float, int> getPriceAndQty(double gap, float mkt_price, float threshold, double iv_per_share,
             float cash, int shares_held, int max_qty, float delta, double skew_power = 2.0) const;

};

class MomentumDecisionEngine final : public IAgentDecisionEngine {
public:
  std::optional<Order> decide_order(const AgentDecisionContext &ctx) const override;
};

class MarketMakerDecisionEngine final : public IAgentDecisionEngine {
public:
  std::optional<Order> decide_order(const AgentDecisionContext &ctx) const override;
  std::vector<Order> decide_orders(const AgentDecisionContext &ctx) const override;
};

class PassiveInvestorDecisionEngine final : public IAgentDecisionEngine {
public:
  std::optional<Order> decide_order(const AgentDecisionContext &ctx) const override;
};

#endif // DECISION_ENGINE_H
