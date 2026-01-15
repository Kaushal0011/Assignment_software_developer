#include "../common/protocol.h"
#include "tick_generator.cpp"
#include <sys/epoll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <vector>
#include <chrono>
#include <iostream>

struct ClientInfo {
    int fd;
    bool slow_consumer;
    size_t failed_sends;
};

class ExchangeSimulator {
public:
    ExchangeSimulator(uint16_t port, size_t num_symbols = 100)
        : port_(port), tick_gen_(num_symbols), sequence_(0), 
          ticks_per_second_(100000), running_(false) {}  // Restored to 100K msg/s
    
    ~ExchangeSimulator() {
        if (server_fd_ >= 0) close(server_fd_);
        if (epoll_fd_ >= 0) close(epoll_fd_);
    }
    
    void start() {
        // Create server socket
        server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd_ < 0) {
            std::cerr << "Failed to create socket\n";
            return;
        }
        
        // Set socket options
        int opt = 1;
        setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        
        // Bind
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(port_);
        
        if (bind(server_fd_, (sockaddr*)&addr, sizeof(addr)) < 0) {
            perror("Bind failed");
            close(server_fd_);
            return;
        }
        
        // Listen
        if (listen(server_fd_, 128) < 0) {
            perror("Listen failed");
            close(server_fd_);
            return;
        }
        
        // Make non-blocking
        fcntl(server_fd_, F_SETFL, O_NONBLOCK);
        
        // Create epoll
        epoll_fd_ = epoll_create1(0);
        if (epoll_fd_ < 0) {
            std::cerr << "Epoll create failed\n";
            return;
        }
        
        // Add server socket to epoll
        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.fd = server_fd_;
        epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, server_fd_, &ev);
        
        running_ = true;
        std::cout << "Server listening on port " << port_ << " for connections...\n";
        std::cout << "Tick rate: " << ticks_per_second_ << " msg/s\n";
        std::cout << "Press Ctrl+C to stop\n";
    }
    
    void run() {
        epoll_event events[64];
        auto next_tick = std::chrono::steady_clock::now();
        auto tick_interval = std::chrono::microseconds(1000000 / ticks_per_second_);
        
        while (running_) {
            // Calculate timeout to next tick
            auto now = std::chrono::steady_clock::now();
            auto timeout_us = std::chrono::duration_cast<std::chrono::microseconds>(
                next_tick - now).count();
            
            if (timeout_us < 0) timeout_us = 0;
            int timeout_ms = timeout_us / 1000;
            
            // Wait for events or timeout
            int nfds = epoll_wait(epoll_fd_, events, 64, timeout_ms);
            
            // Handle events
            for (int i = 0; i < nfds; i++) {
                if (events[i].data.fd == server_fd_) {
                    handle_new_connection();
                } else if (events[i].events & EPOLLIN) {
                    // Client sent data (subscription) - read and discard
                    handle_client_data(events[i].data.fd);
                } else if (events[i].events & (EPOLLERR | EPOLLHUP)) {
                    handle_client_disconnect(events[i].data.fd);
                }
            }
            
            // Generate ticks if time
            now = std::chrono::steady_clock::now();
            if (now >= next_tick) {
                generate_and_broadcast_ticks();
                next_tick += tick_interval;
            }
        }
    }
    
    void set_tick_rate(uint32_t ticks_per_second) {
        ticks_per_second_ = ticks_per_second;
    }
    
    void enable_fault_injection(bool enable) {
        fault_injection_ = enable;
    }

private:
    uint16_t port_;
    int server_fd_ = -1;
    int epoll_fd_ = -1;
    TickGenerator tick_gen_;
    std::vector<ClientInfo> clients_;
    uint32_t sequence_;
    uint32_t ticks_per_second_;
    bool running_;
    bool fault_injection_ = false;
    
    void handle_new_connection() {
        sockaddr_in client_addr{};
        socklen_t addr_len = sizeof(client_addr);
        int client_fd = accept(server_fd_, (sockaddr*)&client_addr, &addr_len);
        
        if (client_fd < 0) return;
        
        std::cout << "Client connected (fd=" << client_fd << ")\n";
        
        // Make non-blocking
        fcntl(client_fd, F_SETFL, O_NONBLOCK);
        
        // Set TCP_NODELAY (disable Nagle)
        int flag = 1;
        setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
        
        // Add to epoll
        epoll_event ev{};
        ev.events = EPOLLIN | EPOLLERR | EPOLLHUP;
        ev.data.fd = client_fd;
        epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, client_fd, &ev);
        
        // Track client
        clients_.push_back({client_fd, false, 0});
        
        std::cout << "Client connected: " << client_fd << " (total: " << clients_.size() << ")\n";
    }
    
    void handle_client_data(int client_fd) {
        // Read and discard subscription data to prevent buffer buildup
        char buffer[4096];
        ssize_t n = recv(client_fd, buffer, sizeof(buffer), MSG_DONTWAIT);
        
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                std::cerr << "recv error: " << strerror(errno) << "\n";
                handle_client_disconnect(client_fd);
            }
        } else if (n == 0) {
            std::cout << "Client closed connection gracefully\n";
            handle_client_disconnect(client_fd);
        } else {
            std::cout << "Received " << n << " bytes from client (subscription)\n";
        }
    }
    
    void handle_client_disconnect(int client_fd) {
        close(client_fd);
        epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, client_fd, nullptr);
        
        // Remove from clients list
        for (auto it = clients_.begin(); it != clients_.end(); ++it) {
            if (it->fd == client_fd) {
                clients_.erase(it);
                break;
            }
        }
        
        std::cout << "Client disconnected: " << client_fd << " (total: " << clients_.size() << ")\n";
    }
    
    void generate_and_broadcast_ticks() {
        uint8_t buffer[sizeof(QuoteMessage)]; // Max message size
        size_t msg_size;
        
        // Generate random symbol tick
        std::uniform_int_distribution<> symbol_dist(0, 99);
        uint16_t symbol_id = symbol_dist(tick_gen_.gen);
        
        tick_gen_.generate_tick(symbol_id, buffer, msg_size);
        
        // Fill in sequence and timestamp
        MessageHeader* hdr = reinterpret_cast<MessageHeader*>(buffer);
        hdr->sequence_number = sequence_++;
        hdr->timestamp_ns = get_timestamp_ns();
        
        broadcast_message(buffer, msg_size);
    }
    
    void broadcast_message(const void* data, size_t len) {
        for (auto& client : clients_) {
            ssize_t sent = send(client.fd, data, len, MSG_DONTWAIT | MSG_NOSIGNAL);
            
            if (sent < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    // TCP send buffer full - slow consumer
                    client.failed_sends++;
                    if (client.failed_sends > 1000) {  // Increased threshold
                        client.slow_consumer = true;
                        std::cout << "Slow consumer detected: " << client.fd << "\n";
                        // Continue anyway, don't disconnect for now
                    }
                } else {
                    // Connection error
                    std::cerr << "send() error on fd " << client.fd << ": " << strerror(errno) << "\n";
                    handle_client_disconnect(client.fd);
                }
            } else if (sent != (ssize_t)len) {
                // Partial send - also indicates slow consumer
                client.failed_sends++;
            } else {
                // Success - reset counter
                client.failed_sends = 0;
            }
        }
    }
    
    uint64_t get_timestamp_ns() {
        timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        return ts.tv_sec * 1000000000ULL + ts.tv_nsec;
    }
};

int main(int argc, char* argv[]) {
    uint16_t port = argc > 1 ? std::atoi(argv[1]) : DEFAULT_PORT;
    size_t num_symbols = argc > 2 ? std::atoi(argv[2]) : 100;
    
    ExchangeSimulator server(port, num_symbols);
    server.start();
    server.run();
    
    return 0;
}
