#include "../common/protocol.h"
#include <cstring>
#include <iostream>

class MessageParser {
public:
    MessageParser() : buffer_pos_(0), expected_seq_(0), gaps_(0) {}
    
    // Parse data from socket, handles fragmentation
    template<typename Callback>
    void parse(const void* data, size_t len, Callback&& on_message) {
        const uint8_t* bytes = static_cast<const uint8_t*>(data);
        size_t offset = 0;
        
        while (offset < len) {
            // Copy to internal buffer
            size_t to_copy = std::min(len - offset, sizeof(buffer_) - buffer_pos_);
            memcpy(buffer_ + buffer_pos_, bytes + offset, to_copy);
            buffer_pos_ += to_copy;
            offset += to_copy;
            
            // Try to parse complete messages
            while (buffer_pos_ >= sizeof(MessageHeader)) {
                MessageHeader* hdr = reinterpret_cast<MessageHeader*>(buffer_);
                size_t msg_size = get_message_size(hdr->message_type);
                
                if (msg_size == 0) {
                    // Invalid message type, skip this byte
                    memmove(buffer_, buffer_ + 1, buffer_pos_ - 1);
                    buffer_pos_--;
                    continue;
                }
                
                if (buffer_pos_ < msg_size) {
                    // Incomplete message, wait for more data
                    break;
                }
                
                // Check sequence number
                if (expected_seq_ > 0 && hdr->sequence_number != expected_seq_) {
                    gaps_++;
                    std::cerr << "Sequence gap: expected " << expected_seq_ 
                              << " got " << hdr->sequence_number << "\n";
                }
                expected_seq_ = hdr->sequence_number + 1;
                
                // Dispatch message
                on_message(buffer_, msg_size, hdr->message_type);
                
                // Remove processed message from buffer
                buffer_pos_ -= msg_size;
                if (buffer_pos_ > 0) {
                    memmove(buffer_, buffer_ + msg_size, buffer_pos_);
                }
            }
        }
    }
    
    size_t get_gap_count() const { return gaps_; }
    void reset_gap_count() { gaps_ = 0; }

private:
    uint8_t buffer_[1024]; // Buffer for incomplete messages
    size_t buffer_pos_;
    uint32_t expected_seq_;
    size_t gaps_;
    
    size_t get_message_size(uint16_t msg_type) {
        switch (msg_type) {
            case MSG_TYPE_TRADE: return sizeof(TradeMessage);
            case MSG_TYPE_QUOTE: return sizeof(QuoteMessage);
            case MSG_TYPE_HEARTBEAT: return sizeof(HeartbeatMessage);
            default: return 0;
        }
    }
};
