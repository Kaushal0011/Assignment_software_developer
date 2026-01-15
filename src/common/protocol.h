#pragma once

#include <cstdint>
#include <ctime>

// Message types
constexpr uint16_t MSG_TYPE_TRADE = 0x01;
constexpr uint16_t MSG_TYPE_QUOTE = 0x02;
constexpr uint16_t MSG_TYPE_HEARTBEAT = 0x03;
constexpr uint16_t MSG_TYPE_SUBSCRIBE = 0xFF;

constexpr uint16_t MAX_SYMBOLS = 500;
constexpr uint16_t DEFAULT_PORT = 9876;

// Header: 16 bytes
struct MessageHeader {
    uint16_t message_type;
    uint32_t sequence_number;
    uint64_t timestamp_ns;
    uint16_t symbol_id;
} __attribute__((packed));

// Trade: 28 bytes
struct TradeMessage {
    MessageHeader header;
    double price;
    uint32_t quantity;
} __attribute__((packed));

// Quote: 40 bytes
struct QuoteMessage {
    MessageHeader header;
    double bid_price;
    uint32_t bid_quantity;
    double ask_price;
    uint32_t ask_quantity;
} __attribute__((packed));

// Heartbeat: 16 bytes
struct HeartbeatMessage {
    MessageHeader header;
} __attribute__((packed));

// Subscribe
struct SubscribeMessage {
    uint8_t command;
    uint16_t count;
    uint16_t symbol_ids[];
} __attribute__((packed));

static_assert(sizeof(MessageHeader) == 16);
static_assert(sizeof(TradeMessage) == 28);
static_assert(sizeof(QuoteMessage) == 40);
static_assert(sizeof(HeartbeatMessage) == 16);


