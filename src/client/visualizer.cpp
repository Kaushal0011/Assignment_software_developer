#include "../common/protocol.h"
#include "../common/cache.cpp"
#include <iostream>
#include <iomanip>
#include <algorithm>
#include <vector>

class Visualizer {
public:
    void display(const SymbolCache& cache, uint64_t msg_count, double msg_rate, 
                 size_t gaps, int uptime_sec) {
        // Clear screen and move cursor to top
        std::cout << "\033[2J\033[H";
        
        // Header
        std::cout << "=== NSE Market Data Feed Handler ===\n";
        std::cout << "Connected to: localhost:9876\n";
        std::cout << "Uptime: " << format_time(uptime_sec) 
                  << " | Messages: " << format_number(msg_count)
                  << " | Rate: " << format_number((uint64_t)msg_rate) << " msg/s\n\n";
        
        // Table header
        std::cout << std::left 
                  << std::setw(10) << "Symbol"
                  << std::setw(12) << "Bid"
                  << std::setw(12) << "Ask"
                  << std::setw(12) << "LTP"
                  << std::setw(10) << "Updates"
                  << "\n";
        std::cout << "────────────────────────────────────────────────────\n";
        
        // Get top 20 symbols by update count (optimized - use partial_sort)
        std::vector<std::pair<uint16_t, uint64_t>> symbol_updates;
        symbol_updates.reserve(MAX_SYMBOLS);
        for (uint16_t i = 0; i < MAX_SYMBOLS; i++) {
            auto snap = cache.get_snapshot(i);
            if (snap.update_count > 0) {
                symbol_updates.push_back({i, snap.update_count});
            }
        }
        
        // Partial sort - only sort top 20 (much faster than full sort)
        size_t top_n = std::min<size_t>(20, symbol_updates.size());
        std::partial_sort(symbol_updates.begin(), 
                         symbol_updates.begin() + top_n,
                         symbol_updates.end(),
                         [](const auto& a, const auto& b) { return a.second > b.second; });
        
        // Display top 20
        for (size_t i = 0; i < top_n; i++) {
            uint16_t sym_id = symbol_updates[i].first;
            auto snap = cache.get_snapshot(sym_id);
            
            std::cout << std::left << std::fixed << std::setprecision(2)
                      << std::setw(10) << ("SYM" + std::to_string(sym_id))
                      << std::setw(12) << snap.best_bid
                      << std::setw(12) << snap.best_ask
                      << std::setw(12) << snap.last_traded_price
                      << std::setw(10) << snap.update_count
                      << "\n";
        }
        
        // Statistics
        std::cout << "\nStatistics:\n";
        std::cout << "  Parser Throughput: " << format_number((uint64_t)msg_rate) << " msg/s\n";
        
        std::cout << std::flush;
    }

private:
    std::string format_time(int seconds) {
        int hours = seconds / 3600;
        int mins = (seconds % 3600) / 60;
        int secs = seconds % 60;
        
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", hours, mins, secs);
        return buf;
    }
    
    std::string format_number(uint64_t num) {
        if (num >= 1000000) {
            return std::to_string(num / 1000000) + "." + 
                   std::to_string((num % 1000000) / 100000) + "M";
        } else if (num >= 1000) {
            return std::to_string(num / 1000) + "." + 
                   std::to_string((num % 1000) / 100) + "K";
        }
        return std::to_string(num);
    }
};
