#include "../common/protocol.h"
#include <random>
#include <cmath>
#include <vector>
#include <chrono>

struct SymbolState {
    double price;
    double volatility;
    double spread_pct;
    double drift;
};

class TickGenerator {
public:
    TickGenerator(size_t num_symbols = 100) 
        : gen(std::chrono::steady_clock::now().time_since_epoch().count()), 
          symbols(num_symbols) {
        // Initialize each symbol
        std::uniform_real_distribution<> price_dist(100.0, 5000.0);
        std::uniform_real_distribution<> vol_dist(0.01, 0.06);
        std::uniform_real_distribution<> spread_dist(0.0005, 0.002);
        std::uniform_int_distribution<> drift_choice(0, 2);
        
        for (size_t i = 0; i < num_symbols; ++i) {
            symbols[i].price = price_dist(gen);
            symbols[i].volatility = vol_dist(gen);
            symbols[i].spread_pct = spread_dist(gen);

            int choice = drift_choice(gen);
            symbols[i].drift = (choice == 0) ? -0.05 : (choice == 1) ? 0.0 : 0.05;
        }
    }
    
    // Generate next tick for a symbol (70% quote, 30% trade)
    void generate_tick(uint16_t symbol_id, void* buffer, size_t& msg_size) {
        std::uniform_real_distribution<> type_dist(0.0, 1.0);
        
        if (type_dist(gen) < 0.7) {
            generate_quote(symbol_id, buffer, msg_size);
        } else {
            generate_trade(symbol_id, buffer, msg_size);
        }
    }

    std::mt19937 gen;
    
private:
    std::vector<SymbolState> symbols;
    
    // Box-Muller transform for normal distribution
    double random_normal() {
        static bool has_spare = false;
        static double spare;
        
        if (has_spare) {
            has_spare = false;
            return spare;
        }
        
        std::uniform_real_distribution<> uniform(0.0, 1.0);
        double u1 = uniform(gen);
        double u2 = uniform(gen);
        
        double r = std::sqrt(-2.0 * std::log(u1));
        double theta = 2.0 * M_PI * u2;
        
        spare = r * std::sin(theta);
        has_spare = true;
        
        return r * std::cos(theta);
    }
    
    // Apply GBM: dS = μ * S * dt + σ * S * dW
    void update_price(SymbolState& symbol, double dt = 0.00001) {  // 10 microseconds at 100K ticks/s
        double dW = random_normal();
        double dS = symbol.drift * symbol.price * dt + symbol.volatility * symbol.price * std::sqrt(dt) * dW;
        symbol.price += dS;
        
        if (symbol.price < 1.0) symbol.price = 1.0; // Prevent negative prices
    }
    
    void generate_quote(uint16_t symbol_id, void* buffer, size_t& msg_size) {
        update_price(symbols[symbol_id]);
        
        QuoteMessage* msg = static_cast<QuoteMessage*>(buffer);
        double mid = symbols[symbol_id].price;
        double spread = mid * symbols[symbol_id].spread_pct;
        
        std::uniform_real_distribution<> split_dist(1.5, 2.5);
        double split = split_dist(gen);
        
        msg->header.message_type = MSG_TYPE_QUOTE;
        msg->header.symbol_id = symbol_id;
        msg->bid_price = mid - spread / split;
        msg->ask_price = mid + spread / split;
        
        std::uniform_int_distribution<> qty_dist(100, 10000);
        msg->bid_quantity = qty_dist(gen);
        msg->ask_quantity = qty_dist(gen);
        
        msg_size = sizeof(QuoteMessage);
    }
    
    void generate_trade(uint16_t symbol_id, void* buffer, size_t& msg_size) {
        TradeMessage* msg = static_cast<TradeMessage*>(buffer);
        
        msg->header.message_type = MSG_TYPE_TRADE;
        msg->header.symbol_id = symbol_id;
        msg->price = symbols[symbol_id].price;
        
        std::uniform_int_distribution<> qty_dist(100, 5000);
        msg->quantity = qty_dist(gen);
        
        msg_size = sizeof(TradeMessage);
    }
};
