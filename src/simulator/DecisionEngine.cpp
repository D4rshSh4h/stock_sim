#include "simulator/DecisionEngine.h"
#include "simulator/rng.h"
#include <random>
#include <cmath>
#include <algorithm>

bool RandomDecisionEngine::decide2() const {
  std::bernoulli_distribution dist(0.5);
  return dist(get_rng());
}

int RandomDecisionEngine::decide3() const {
  std::uniform_int_distribution<> dist(0, 2);
  return dist(get_rng());
}

//Creates a buy order from a distribution of mkt price +- delta
std::optional<Order> RandomDecisionEngine::agent_buy(const AgentDecisionContext &ctx) const {
  std::uniform_real_distribution<float> price_dist;
  float delta = RANGE * ctx.current_price;
  if (ctx.current_price == 0.00f) {
    price_dist = std::uniform_real_distribution<float>(0, RANGE);
  } else {
    price_dist = std::uniform_real_distribution<float>(ctx.current_price - delta,
                                                       ctx.current_price + delta);
  }

  float price = price_dist(get_rng());
  if (ctx.cash < price) {
    return std::nullopt;
  }
  int max_shares = std::floor(ctx.cash/price);
  int shares_to_buy = std::uniform_int_distribution<>(1, max_shares)(get_rng());
  return std::make_optional(Order(float_to_int_price(price), ctx.agent_id,
                                  OrderType::Buy, ctx.current_time,
                                  OrderStatus::Active, shares_to_buy));
}

//Creates a sell order from a distribution of mkt price +- delta
std::optional<Order> RandomDecisionEngine::agent_sell(const AgentDecisionContext &ctx) const {
  std::uniform_real_distribution<float> price_dist;
  float delta = RANGE * ctx.current_price;
  if (ctx.current_price == 0.00f) {
    price_dist = std::uniform_real_distribution<float>(0, RANGE);
  } else {
    price_dist = std::uniform_real_distribution<float>(ctx.current_price - delta,
                                                       ctx.current_price + delta);
  }

  float price = price_dist(get_rng());
  if (ctx.shares < 1) {
    return std::nullopt;
  }
  int shares_to_sell = std::uniform_int_distribution<>(1, ctx.shares)(get_rng());
  return std::make_optional(Order(float_to_int_price(price), ctx.agent_id,
                                  OrderType::Sell, ctx.current_time,
                                  OrderStatus::Active, shares_to_sell));
}

//Decides whether the agent buys, sells or holds. Takes agents resources into account
std::optional<Order> RandomDecisionEngine::decide_order(const AgentDecisionContext &ctx) const {
  if (ctx.shares == 0) {
    bool decision = decide2();
    if (decision) {
      return agent_buy(ctx);
    }
    return std::nullopt;
  }

  if (ctx.cash == 0) {
    bool decision = decide2();
    if (decision) {
      return agent_sell(ctx);
    }
    return std::nullopt;
  }

  int decision = decide3();
  if (decision == 0) {
    return agent_buy(ctx);
  }
  if (decision == 1) {
    return agent_sell(ctx);
  }
  return std::nullopt;
}

float IVDecisionEngine::calculate_intrinsic_value(const AgentDecisionContext &ctx) const {
  float intr_value = 0;
  // g_s is stored in thousandths (e.g. 200 -> 20% short-term growth)
  float short_rate = ctx.g_s / 1000.0f;
  float discount_rate = ctx.interest_rate + EQUITY_RISK_PREMIUM;
  float temp_calc;
  for(int i = 1; i <= ctx.n; i++){
    temp_calc = ((1 + short_rate) / (1 + discount_rate));
    intr_value += std::pow(temp_calc, i);
  }
  float TV = calculate_terminal_value(ctx);
  return (intr_value * ctx.company_fcf) + TV;
 
}

float IVDecisionEngine::calculate_terminal_value(const AgentDecisionContext &ctx) const {
  // Discount with risk-free rate + equity risk premium so discount rate stays above GDP growth.
  float discount_rate = ctx.interest_rate + EQUITY_RISK_PREMIUM;
  float excess_return = discount_rate - GDP_GROWTH_RATE;
  constexpr float min_excess = 0.005f;
  if (excess_return < min_excess) {
    excess_return = min_excess;
  }
  float s_r = ctx.g_s / 1000.0f;
  float temp1 = (1 + GDP_GROWTH_RATE) / excess_return;
  float temp2 = (1 + s_r) / (1 + discount_rate);
  float temp3 = std::pow(temp2, ctx.n);
  return ctx.company_fcf * temp1 * temp3;

}

// Gap = IV per share - market price
double IVDecisionEngine::computeGap(double iv, float mkt_price) const {
    return (iv/TOTAL_SHARES) - mkt_price;
}

// Returns {price, qty}. qty: positive=buy, negative=sell, 0=hold (price=mkt_price on hold).
// Threshold is the minimum gap to trigger a trade.
// delta is a fraction of mkt_price (same convention as RandomDecisionEngine / RANGE).
std::pair<float, int> IVDecisionEngine::getPriceAndQty(double gap, float mkt_price, float threshold, double iv_per_share,
             float cash, int shares_held, int max_qty, float delta, double skew_power) const {
    if (gap <= threshold && gap >= -threshold) return {mkt_price, 0};

    bool is_buy = gap > threshold;

    double normalised_gap = std::min(std::abs(gap) / std::max(static_cast<double>(mkt_price), 1e-6), 1.0);

    static thread_local std::uniform_real_distribution<double> unif(0.0, 1.0);
    double u = unif(get_rng());
    double lower, upper, t;
    double price_delta = static_cast<double>(delta) * mkt_price;
    if (is_buy) {
        lower = mkt_price - price_delta;
        upper = std::min(iv_per_share, mkt_price + 3.0 * price_delta);
        t = std::pow(u, skew_power);
    } else {
        lower = std::max(iv_per_share, mkt_price - 3.0 * price_delta);
        upper = mkt_price + price_delta;
        t = std::pow(u, 1.0 / skew_power);
    }
    if (upper < lower) std::swap(lower, upper);
    if (lower < 0.0) lower = 0.0;
    float price = static_cast<float>(lower + (upper - lower) * t);
    if (price <= 0.0f) return {mkt_price, 0};

    
    int capacity = is_buy
        ? static_cast<int>(std::floor(cash / price))
        : shares_held;
    if (max_qty > 0) {
        capacity = std::min(capacity, max_qty);
    }

    double raw_qty = normalised_gap * static_cast<double>(capacity);
    double resource_cap = is_buy
        ? cash / std::max(iv_per_share, 1e-6)
        : static_cast<double>(shares_held);
    double clamped = std::min({raw_qty, resource_cap, static_cast<double>(capacity)});
    int qty = static_cast<int>(std::floor(std::max(clamped, 0.0)));

    return {price, is_buy ? qty : -qty};
}

//Need to check order status - decide what to do if pending
std::optional<Order> IVDecisionEngine::decide_order(const AgentDecisionContext &ctx) const {
  float IV = calculate_intrinsic_value(ctx);
  double iv_per_share = static_cast<double>(IV) / TOTAL_SHARES;

  // Use actionable live book price when available to prevent deadlocks on stale LastPrice
  float ref_price = ctx.current_price;
  if (ctx.best_ask.has_value() && iv_per_share > *ctx.best_ask + THRESHOLD) {
    ref_price = *ctx.best_ask;
  } else if (ctx.best_bid.has_value() && iv_per_share < *ctx.best_bid - THRESHOLD) {
    ref_price = *ctx.best_bid;
  } else if (ctx.best_bid.has_value() && ctx.best_ask.has_value()) {
    ref_price = (*ctx.best_bid + *ctx.best_ask) / 2.0f;
  }

  double gap = computeGap(IV, ref_price);
  auto pair = getPriceAndQty(gap, ref_price, THRESHOLD, iv_per_share, ctx.cash, ctx.shares, 0, RANGE);

  if (pair.second != 0) {
    return std::make_optional(Order(float_to_int_price(pair.first), ctx.agent_id,
                                  pair.second > 0 ? OrderType::Buy : OrderType::Sell,
                                  ctx.current_time, OrderStatus::Active, std::abs(pair.second)));
  }
  return std::nullopt;
}

std::optional<Order> MomentumDecisionEngine::decide_order(const AgentDecisionContext &ctx) const {
  if (ctx.prev_price <= 0.0f || ctx.current_price <= 0.0f) {
    return std::nullopt;
  }

  float ret = (ctx.current_price - ctx.prev_price) / ctx.prev_price;
  if (std::abs(ret) < MOMENTUM_THRESHOLD) {
    // When trend stalls, gradually unwind overweight share positions so momentum traders don't hoard the float
    float equity_val = ctx.shares * ctx.current_price;
    float total_val = ctx.cash + equity_val;
    if (ctx.shares >= 1 && total_val > 0.0f && (equity_val / total_val) > 0.6f) {
      float base_price = ctx.best_bid.has_value() ? *ctx.best_bid : ctx.current_price;
      float price = int_to_float_price(float_to_int_price(std::max(0.01f, base_price)));
      int qty = std::max(1, static_cast<int>(std::floor(ctx.shares * MOMENTUM_STALL_TRIM_FRAC)));
      qty = std::min(qty, ctx.shares);
      return std::make_optional(Order(float_to_int_price(price), ctx.agent_id,
                                      OrderType::Sell, ctx.current_time,
                                      OrderStatus::Active, qty));
    }
    return std::nullopt;
  }

  float strength = std::min(std::abs(ret) / (5.0f * MOMENTUM_THRESHOLD), 1.0f);
  std::uniform_real_distribution<float> jitter(-RANGE * 0.2f, RANGE * 0.2f);

  if (ret > 0.0f) {
    // Upward momentum: buy near ask / current price
    float base_price = ctx.best_ask.has_value() ? *ctx.best_ask : ctx.current_price;
    float price = int_to_float_price(float_to_int_price(std::max(0.01f, base_price * (1.0f + jitter(get_rng())))));
    if (price <= 0.0f || ctx.cash < price) {
      return std::nullopt;
    }
    int max_shares = static_cast<int>(std::floor(ctx.cash / price));
    int qty = std::max(1, static_cast<int>(std::floor(max_shares * MOMENTUM_MAX_POSITION_FRAC * strength)));
    qty = std::min(qty, max_shares);
    return std::make_optional(Order(float_to_int_price(price), ctx.agent_id,
                                    OrderType::Buy, ctx.current_time,
                                    OrderStatus::Active, qty));
  } else {
    // Downward momentum: sell near bid / current price
    if (ctx.shares < 1) {
      return std::nullopt;
    }
    float base_price = ctx.best_bid.has_value() ? *ctx.best_bid : ctx.current_price;
    float price = std::max(0.01f, base_price * (1.0f + jitter(get_rng())));
    int qty = std::max(1, static_cast<int>(std::floor(ctx.shares * MOMENTUM_MAX_POSITION_FRAC * strength)));
    qty = std::min(qty, ctx.shares);
    return std::make_optional(Order(float_to_int_price(price), ctx.agent_id,
                                    OrderType::Sell, ctx.current_time,
                                    OrderStatus::Active, qty));
  }
}

std::optional<Order> MarketMakerDecisionEngine::decide_order(const AgentDecisionContext &ctx) const {
  auto orders = decide_orders(ctx);
  if (orders.empty()) return std::nullopt;
  return orders.front();
}

std::vector<Order> MarketMakerDecisionEngine::decide_orders(const AgentDecisionContext &ctx) const {
  std::vector<Order> orders;
  float ref_price = ctx.current_price;
  if (ctx.best_bid.has_value() && ctx.best_ask.has_value()) {
    ref_price = (*ctx.best_bid + *ctx.best_ask) / 2.0f;
  }
  if (ref_price <= 0.0f) {
    return orders;
  }

  // Slight inventory skew: if overweight shares, shift quotes down; if overweight cash, shift up
  float equity_val = ctx.shares * ref_price;
  float total_val = ctx.cash + equity_val;
  float inv_imbalance = (total_val > 0.0f) ? ((equity_val / total_val) - 0.5f) : 0.0f;
  float skew = inv_imbalance * MM_INVENTORY_SKEW;

  std::uniform_real_distribution<float> spread_jitter(0.8f, 1.2f);
  float half_spread = MM_HALF_SPREAD * spread_jitter(get_rng());

  float bid_price = int_to_float_price(float_to_int_price(std::max(0.01f, ref_price * (1.0f - half_spread - skew))));
  float ask_price = int_to_float_price(float_to_int_price(std::max(bid_price + 0.01f, ref_price * (1.0f + half_spread - skew))));

  if (ctx.cash >= bid_price) {
    int max_buy = static_cast<int>(std::floor(ctx.cash / bid_price));
    int buy_qty = std::max(1, static_cast<int>(std::floor(max_buy * MM_ORDER_FRAC)));
    buy_qty = std::min(buy_qty, max_buy);
    if (buy_qty > 0) {
      orders.emplace_back(float_to_int_price(bid_price), ctx.agent_id,
                          OrderType::Buy, ctx.current_time,
                          OrderStatus::Active, buy_qty);
    }
  }

  if (ctx.shares >= 1) {
    int sell_qty = std::max(1, static_cast<int>(std::floor(ctx.shares * MM_ORDER_FRAC)));
    sell_qty = std::min(sell_qty, ctx.shares);
    if (sell_qty > 0) {
      orders.emplace_back(float_to_int_price(ask_price), ctx.agent_id,
                          OrderType::Sell, ctx.current_time,
                          OrderStatus::Active, sell_qty);
    }
  }

  return orders;
}

std::optional<Order> PassiveInvestorDecisionEngine::decide_order(const AgentDecisionContext &ctx) const {
  if ((ctx.current_time + ctx.agent_id) % PASSIVE_BUY_INTERVAL != 0) {
    return std::nullopt;
  }

  float base_price = ctx.best_ask.has_value() ? *ctx.best_ask : ctx.current_price;
  float price = int_to_float_price(float_to_int_price(base_price * (1.0f + RANGE * 0.25f)));
  if (price <= 0.0f) {
    return std::nullopt;
  }

  // Cap per-interval spend to the cycle-scaled DCA budget so passive investors buy steadily
  float cycle_factor = 0.25f + 0.75f * (0.5f + 0.5f * ctx.business_cycle);
  float dca_budget = std::min(ctx.cash, std::max(ctx.reserve_cash, 0.0f) * PASSIVE_BASE_BUY_FRAC * cycle_factor);
  if (dca_budget < price) {
    return std::nullopt;
  }

  int qty = static_cast<int>(std::floor(dca_budget / price));
  if (qty <= 0) {
    return std::nullopt;
  }

  return std::make_optional(Order(float_to_int_price(price), ctx.agent_id,
                                  OrderType::Buy, ctx.current_time,
                                  OrderStatus::Active, qty));
}