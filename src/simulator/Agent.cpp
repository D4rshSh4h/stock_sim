#include "simulator/Agent.h"
#include "simulator/DecisionEngine.h"
#include "simulator/Simulator.h"
#include "io/file_handler.h"
#include <algorithm>
#include <optional>

//Agent types:


Agent::Agent(Simulator &sim, const IAgentDecisionEngine &decision_engine, int id,
             float cash, int shares, AgentState state, AgentBehaviour behaviour, int time_horizon,
             AgentPersonality personality, float reserve_cash)
    : simulator(sim), decision_engine(decision_engine), id(id), cash(cash),
      shares(shares), state(state), behaviour(behaviour), personality(personality),
      time_horizon(time_horizon), reserve_cash(reserve_cash) {}
Agent::~Agent() {}

//Calls functions to place an order via simulator
void Agent::place_order(Order &order) {
  float order_price = int_to_float_price(order.getPrice());
  log_order(order.getTimePlaced(),
            id,
            static_cast<int>(order.getTradeType()),
            order_price,
            order.getQty(),
            growth_rate,
            static_cast<int>(behaviour),
            time_horizon,
            cash,
            shares,
            simulator.get_current_price());

  if (order.getTradeType() == OrderType::Buy) {
    cash -= order_price * order.getQty(); // Deduct cash immediately before matching
    simulator.simulator_buy_trade(order);
  } else {
    shares -= order.getQty(); // Deduct shares immediately before matching
    simulator.simulator_sell_trade(order);
  }
}

//Main function for the agent --> passes context through decision engine and handles its output
void Agent::run(int time, std::pair<int, float>& world_data, float business_cycle) {
  if (cash == 0 && shares == 0 && reserve_cash == 0) {
    state = AgentState::Liquid;
    return;
  }

  // Passive investors deploy reserve cash on their scheduled interval, scaled by good/bad times
  if (personality == AgentPersonality::Passive &&
      (time + id) % PASSIVE_BUY_INTERVAL == 0 &&
      reserve_cash > 0.0f) {
    float cycle_factor = 0.25f + 0.75f * (0.5f + 0.5f * business_cycle);
    float drip = std::min(reserve_cash, reserve_cash * PASSIVE_BASE_BUY_FRAC * cycle_factor);
    reserve_cash -= drip;
    cash += drip;
  }

  auto best_bid_int = simulator.get_buy_book().best_bid_price();
  auto best_ask_int = simulator.get_sell_book().best_ask_price();
  std::optional<float> best_bid = best_bid_int.has_value()
      ? std::make_optional(int_to_float_price(*best_bid_int))
      : std::nullopt;
  std::optional<float> best_ask = best_ask_int.has_value()
      ? std::make_optional(int_to_float_price(*best_ask_int))
      : std::nullopt;

  float prev_price = simulator.get_price(time - MOMENTUM_LOOKBACK);
  if (prev_price <= 0.0f) {
    prev_price = simulator.get_current_price();
  }

  AgentDecisionContext ctx{
      id,
      cash,
      shares,
      simulator.get_current_price(),
      time,
    world_data.first, //fcf
    world_data.second, //interest_rate
    growth_rate,
    time_horizon,
    best_bid,
    best_ask,
    prev_price,
    business_cycle,
    reserve_cash
  };
  std::vector<Order> orders = decision_engine.decide_orders(ctx);
  for (Order &order : orders) {
    place_order(order);
    if (order.getTradeType() == OrderType::Buy) {
      state = AgentState::Buying;
    } else {
      state = AgentState::Selling;
    }
  }
}



int Agent::get_id() const { return id; }

AgentState Agent::get_state() const { return state; }
float Agent::get_cash() const { return cash; }
float Agent::get_reserve_cash() const { return reserve_cash; }
void Agent::add_reserve_cash(float amount) { reserve_cash += amount; }
int Agent::get_shares() const { return shares; }

/*
void Agent::run_agent() {
  run();
}
*/


void Agent::change_state(AgentState new_state, float added_cash, int added_shares) {
  //apply_state_change(new_state, added_cash, added_shares);
  state = new_state;
  cash += added_cash;
  shares += added_shares;
}   

void Agent::set_growth_rate(int rate) {
    growth_rate = rate;
}

void Agent::set_time_horizon(int horizon) {
    time_horizon = horizon;
}

int Agent::get_growth_rate() const {
    return growth_rate;
}

int Agent::get_time_horizon() const {
    return time_horizon;
}

AgentBehaviour Agent::get_behaviour() const {
    return behaviour;
}

AgentPersonality Agent::get_personality() const {
    return personality;
}