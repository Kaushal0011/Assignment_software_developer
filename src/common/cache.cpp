#ifndef CACHE_CPP_INCLUDED
#define CACHE_CPP_INCLUDED

#include "protocol.h"
#include <atomic>
#include <array>

struct MarketState {
    std::atomic<double> best_bid;
    std::atomic<double> best_ask;
    std::atomic<uint32_t> bid_quantity;
    std::atomic<uint32_t> ask_quantity;
    std::atomic<double> last_traded_price;
    std::atomic<uint32_t> last_traded_quantity;
    std::atomic<uint64_t> last_update_time;
    std::atomic<uint64_t> update_count;
    
    MarketState() {
        best_bid.store(0.0, std::memory_order_relaxed);
        best_ask.store(0.0, std::memory_order_relaxed);
        bid_quantity.store(0, std::memory_order_relaxed);
        ask_quantity.store(0, std::memory_order_relaxed);
        last_traded_price.store(0.0, std::memory_order_relaxed);
        last_traded_quantity.store(0, std::memory_order_relaxed);
        last_update_time.store(0, std::memory_order_relaxed);
        update_count.store(0, std::memory_order_relaxed);
    }
};

class SymbolCache {
public:
    SymbolCache() {}
    
    void update_quote(uint16_t symbol_id, double bid, uint32_t bid_qty, 
                      double ask, uint32_t ask_qty, uint64_t timestamp) {
        if (symbol_id >= MAX_SYMBOLS) return;
        
        auto& state = states_[symbol_id];
        state.best_bid.store(bid, std::memory_order_release);
        state.bid_quantity.store(bid_qty, std::memory_order_release);
        state.best_ask.store(ask, std::memory_order_release);
        state.ask_quantity.store(ask_qty, std::memory_order_release);
        state.last_update_time.store(timestamp, std::memory_order_release);
        state.update_count.fetch_add(1, std::memory_order_relaxed);
    }
    
    void update_trade(uint16_t symbol_id, double price, uint32_t quantity, 
                      uint64_t timestamp) {
        if (symbol_id >= MAX_SYMBOLS) return;
        
        auto& state = states_[symbol_id];
        state.last_traded_price.store(price, std::memory_order_release);
        state.last_traded_quantity.store(quantity, std::memory_order_release);
        state.last_update_time.store(timestamp, std::memory_order_release);
        state.update_count.fetch_add(1, std::memory_order_relaxed);
    }
    
    struct Snapshot {
        double best_bid;
        double best_ask;
        uint32_t bid_quantity;
        uint32_t ask_quantity;
        double last_traded_price;
        uint32_t last_traded_quantity;
        uint64_t last_update_time;
        uint64_t update_count;
    };
    
    Snapshot get_snapshot(uint16_t symbol_id) const {
        if (symbol_id >= MAX_SYMBOLS) return {};
        
        const auto& state = states_[symbol_id];
        Snapshot snap;
        snap.best_bid = state.best_bid.load(std::memory_order_acquire);
        snap.best_ask = state.best_ask.load(std::memory_order_acquire);
        snap.bid_quantity = state.bid_quantity.load(std::memory_order_acquire);
        snap.ask_quantity = state.ask_quantity.load(std::memory_order_acquire);
        snap.last_traded_price = state.last_traded_price.load(std::memory_order_acquire);
        snap.last_traded_quantity = state.last_traded_quantity.load(std::memory_order_acquire);
        snap.last_update_time = state.last_update_time.load(std::memory_order_acquire);
        snap.update_count = state.update_count.load(std::memory_order_relaxed);
        return snap;
    }

private:
    std::array<MarketState, MAX_SYMBOLS> states_;
};

#endif // CACHE_CPP_INCLUDED
