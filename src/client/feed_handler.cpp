#include "../common/protocol.h"
#include "../common/cache.cpp"
#include "../common/latency_tracker.cpp"
#include "socket.cpp"
#include "parser.cpp"
#include "visualizer.cpp"
#include <sys/epoll.h>
#include <iostream>
#include <vector>
#include <chrono>
#include <thread>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <iomanip>

class FeedHandler {
public:
    FeedHandler(const std::string& host, uint16_t port) 
        : host_(host), port_(port), running_(false), msg_count_(0), 
          start_time_(std::chrono::steady_clock::now()) {
        setup_terminal();
    }
    
    ~FeedHandler() {
        restore_terminal();
    }
    
    bool connect() {
        if (!socket_.connect(host_, port_)) {
            std::cerr << "Failed to connect to " << host_ << ":" << port_ << "\n";
            return false;
        }
        
        std::cout << "Connected to " << host_ << ":" << port_ << "\n";
        
        // Subscribe to all symbols
        std::vector<uint16_t> symbols;
        for (uint16_t i = 0; i < MAX_SYMBOLS; i++) {
            symbols.push_back(i);
        }
        
        if (!socket_.send_subscription(symbols)) {
            std::cerr << "Failed to send subscription\n";
            return false;
        }
        
        std::cout << "Subscribed to " << symbols.size() << " symbols\n";
        return true;
    }
    
    void run() {
        running_ = true;
        uint8_t buffer[65536];  // 64KB buffer for high throughput
        
        auto last_display = std::chrono::steady_clock::now();
        
        while (running_) {
            // Check for keyboard input
            if (check_keyboard()) {
                char c;
                if (read(STDIN_FILENO, &c, 1) == 1) {
                    if (c == 'q' || c == 'Q') {
                        break;
                    } else if (c == 'r' || c == 'R') {
                        // Reset statistics
                        msg_count_ = 0;
                        start_time_ = std::chrono::steady_clock::now();
                        parser_.reset_gap_count();
                        latency_tracker_.reset();
                    }
                }
            }
            
            // Receive data
            ssize_t n = socket_.receive(buffer, sizeof(buffer));
            
            if (n < 0) {
                // Real connection error - close socket before reconnecting
                std::cerr << "\nConnection lost (receive returned " << n << "), reconnecting...\n";
                socket_.disconnect();
                std::this_thread::sleep_for(std::chrono::seconds(2));
                if (!connect()) {
                    std::cerr << "Failed to reconnect, exiting...\n";
                    break;
                }
                continue;
            }
            
            if (n == 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            } else {
                // Parse messages
                parser_.parse(buffer, n, [this](const void* msg, size_t len, uint16_t type) {
                    handle_message(msg, len, type);
                });
            }
            
            // Update display every 500ms
            auto now = std::chrono::steady_clock::now();
            if (now - last_display >= std::chrono::milliseconds(500)) {
                auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                    now - start_time_).count();
                double rate = msg_count_ / std::max(elapsed, 1L);
                
                visualizer_.display(cache_, msg_count_, rate, 
                                  parser_.get_gap_count(), elapsed);
                
                // Display latency stats
                auto stats = latency_tracker_.get_stats();
                if (stats.count > 0) {
                    std::cout << "  End-to-End Latency: p50=" << std::fixed << std::setprecision(1)
                              << stats.p50_us << "μs p99=" << stats.p99_us 
                              << "μs p999=" << stats.p999_us << "μs\n";
                }
                std::cout << "  Sequence Gaps: " << parser_.get_gap_count() << "\n";
                std::cout << "  Cache Updates: ";
                if (msg_count_ >= 1000000) std::cout << msg_count_/1000000.0 << "M";
                else if (msg_count_ >= 1000) std::cout << msg_count_/1000.0 << "K";
                else std::cout << msg_count_;
                std::cout << "\n\nPress 'q' to quit, 'r' to reset stats\n";
                std::cout << std::flush;
                
                last_display = now;
            }
        }
        
        restore_terminal();
    }
    
    void stop() {
        running_ = false;
    }
    
    const SymbolCache& get_cache() const {
        return cache_;
    }

private:
    std::string host_;
    uint16_t port_;
    MarketDataSocket socket_;
    MessageParser parser_;
    SymbolCache cache_;
    Visualizer visualizer_;
    LatencyTracker latency_tracker_;
    bool running_;
    uint64_t msg_count_;
    std::chrono::steady_clock::time_point start_time_;
    struct termios orig_termios_;
    
    void handle_message(const void* msg, size_t /*len*/, uint16_t type) {
        msg_count_++;
        
        const MessageHeader* hdr = static_cast<const MessageHeader*>(msg);
        
        // Record latency for all messages
        latency_tracker_.record(hdr->timestamp_ns);
        
        switch (type) {
            case MSG_TYPE_QUOTE: {
                const QuoteMessage* qmsg = static_cast<const QuoteMessage*>(msg);
                cache_.update_quote(
                    hdr->symbol_id,
                    qmsg->bid_price,
                    qmsg->bid_quantity,
                    qmsg->ask_price,
                    qmsg->ask_quantity,
                    hdr->timestamp_ns
                );
                break;
            }
            
            case MSG_TYPE_TRADE: {
                const TradeMessage* tmsg = static_cast<const TradeMessage*>(msg);
                cache_.update_trade(
                    hdr->symbol_id,
                    tmsg->price,
                    tmsg->quantity,
                    hdr->timestamp_ns
                );
                break;
            }
            
            case MSG_TYPE_HEARTBEAT:
                // Heartbeat received
                break;
        }
    }
    
    void setup_terminal() {
        tcgetattr(STDIN_FILENO, &orig_termios_);
        struct termios raw = orig_termios_;
        raw.c_lflag &= ~(ICANON | ECHO);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
        
        int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
        fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
    }
    
    void restore_terminal() {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios_);
        std::cout << "\033[2J\033[H"; // Clear screen
        std::cout << "Disconnected.\n";
    }
    
    bool check_keyboard() {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(STDIN_FILENO, &fds);
        
        struct timeval tv = {0, 0};
        return select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) > 0;
    }
};

int main(int argc, char* argv[]) {
    std::string host = argc > 1 ? argv[1] : "localhost";
    uint16_t port = argc > 2 ? std::atoi(argv[2]) : DEFAULT_PORT;
    
    FeedHandler handler(host, port);
    
    if (!handler.connect()) {
        return 1;
    }
    
    handler.run();
    
    return 0;
}
