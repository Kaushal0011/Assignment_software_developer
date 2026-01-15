#include "../common/protocol.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstring>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <iostream>

class MarketDataSocket {
public:
    MarketDataSocket() : sockfd_(-1), epoll_fd_(-1), connected_(false) {}
    
    ~MarketDataSocket() {
        disconnect();
    }
    
    bool connect(const std::string& host, uint16_t port, uint32_t timeout_ms = 5000) {
        // If already connected, don't reconnect
        if (connected_) {
            return true;
        }
        
        int retry_count = 0;
        int backoff_ms = 100;
        
        while (retry_count < 5) {
            sockfd_ = socket(AF_INET, SOCK_STREAM, 0);
            if (sockfd_ < 0) return false;
            
            // Set non-blocking
            fcntl(sockfd_, F_SETFL, O_NONBLOCK);
            
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(port);
            inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
            
            int ret = ::connect(sockfd_, (sockaddr*)&addr, sizeof(addr));
            if (ret == 0 || (ret < 0 && errno == EINPROGRESS)) {
                // Wait for connection with timeout
                fd_set writefds;
                FD_ZERO(&writefds);
                FD_SET(sockfd_, &writefds);
                
                timeval tv;
                tv.tv_sec = timeout_ms / 1000;
                tv.tv_usec = (timeout_ms % 1000) * 1000;
                
                if (select(sockfd_ + 1, nullptr, &writefds, nullptr, &tv) > 0) {
                    int error = 0;
                    socklen_t len = sizeof(error);
                    getsockopt(sockfd_, SOL_SOCKET, SO_ERROR, &error, &len);
                    
                    if (error == 0) {
                        // Connected successfully
                        set_tcp_nodelay(true);
                        set_recv_buffer_size(4 * 1024 * 1024);
                        
                        // Create epoll
                        epoll_fd_ = epoll_create1(0);
                        epoll_event ev{};
                        ev.events = EPOLLIN | EPOLLET; // Edge-triggered
                        ev.data.fd = sockfd_;
                        epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, sockfd_, &ev);
                        
                        connected_ = true;
                        return true;
                    }
                }
            }
            
            // Connection failed, retry with backoff
            close(sockfd_);
            sockfd_ = -1;
            std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
            backoff_ms *= 2; // Exponential backoff
            retry_count++;
        }
        
        return false;
    }
    
    ssize_t receive(void* buffer, size_t max_len) {
        if (!connected_) return -1;
        
        // Wait for data with epoll (non-blocking with timeout)
        epoll_event events[1];
        int nfds = epoll_wait(epoll_fd_, events, 1, 10); // 10ms timeout for better throughput
        
        if (nfds < 0) {
            if (errno == EINTR) return 0; // Interrupted, not an error
            connected_ = false;
            return -1; // Real error
        }
        
        if (nfds == 0) {
            return 0; // Timeout - no data available, not an error
        }
        
        // Check for errors
        if (events[0].events & (EPOLLERR | EPOLLHUP)) {
            std::cerr << "Socket error detected: EPOLLERR=" << (events[0].events & EPOLLERR ? "yes" : "no") 
                      << " EPOLLHUP=" << (events[0].events & EPOLLHUP ? "yes" : "no") << "\n";
            connected_ = false;
            return -1;
        }
        
        ssize_t total = 0;
        while (true) {
            ssize_t n = recv(sockfd_, (char*)buffer + total, max_len - total, MSG_DONTWAIT);
            
            if (n > 0) {
                total += n;
            } else if (n == 0) {
                // Connection closed
                connected_ = false;
                return total > 0 ? total : -1;
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    // No more data available
                    return total > 0 ? total : 0;
                } else if (errno == EINTR) {
                    continue; // Interrupted, retry
                } else {
                    // Real error
                    connected_ = false;
                    return -1;
                }
            }
        }
    }
    
    bool send_subscription(const std::vector<uint16_t>& symbol_ids) {
        size_t msg_size = sizeof(SubscribeMessage) + symbol_ids.size() * sizeof(uint16_t);
        uint8_t* buffer = new uint8_t[msg_size];
        
        SubscribeMessage* msg = (SubscribeMessage*)buffer;
        msg->command = MSG_TYPE_SUBSCRIBE;
        msg->count = symbol_ids.size();
        
        for (size_t i = 0; i < symbol_ids.size(); i++) {
            msg->symbol_ids[i] = symbol_ids[i];
        }
        
        ssize_t sent = send(sockfd_, buffer, msg_size, 0);
        delete[] buffer;
        
        return sent == (ssize_t)msg_size;
    }
    
    bool is_connected() const {
        return connected_;
    }
    
    void disconnect() {
        if (sockfd_ >= 0) {
            close(sockfd_);
            sockfd_ = -1;
        }
        if (epoll_fd_ >= 0) {
            close(epoll_fd_);
            epoll_fd_ = -1;
        }
        connected_ = false;
    }
    
    bool set_tcp_nodelay(bool enable) {
        int flag = enable ? 1 : 0;
        return setsockopt(sockfd_, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag)) == 0;
    }
    
    bool set_recv_buffer_size(size_t bytes) {
        int size = bytes;
        return setsockopt(sockfd_, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size)) == 0;
    }
    
    bool set_socket_priority(int priority) {
        return setsockopt(sockfd_, SOL_SOCKET, SO_PRIORITY, &priority, sizeof(priority)) == 0;
    }
    
    int get_fd() const { return sockfd_; }
    int get_epoll_fd() const { return epoll_fd_; }

private:
    int sockfd_;
    int epoll_fd_;
    bool connected_;
};
