# Design Document - NSE Market Data Feed Handler

## Overview

Built a market data feed handler for the NSE assignment. The goal was to simulate realistic market ticks and process them with minimal latency. Spent most of the time debugging connection issues and optimizing the hot path.

### What it does:
- **Server**: Generates fake market data using some math formula (Geometric Brownian Motion)
- **Client**: Receives data over TCP, parses it, and shows it in the terminal
- **Goal**: Handle 100K messages/second without dropping anything

### Architecture
```
Server (generates ticks) → TCP socket → Client (parses + displays)
```

Pretty straightforward. Server broadcasts to all connected clients, client receives and updates a cache.

## Component Breakdown

### 1. Protocol Design (`protocol.h`)

I kept the protocol simple - just binary structs that get cast directly from the socket buffer. No fancy serialization or anything.

**Message types:**
- Quote (40 bytes): bid/ask/quantity - 70% of messages
- Trade (28 bytes): price/quantity - 30% of messages  
- Heartbeat (16 bytes): keepalive
- Subscribe (variable): client tells server what it wants

**Why binary?**
- Fast - just memcpy and pointer casting
- Compact - no JSON overhead
- Zero-copy parsing - don't need to allocate/copy anything

I used `__attribute__((packed))` to make sure there's no padding. Learned the hard way that struct alignment can mess things up.

### 2. Tick Generation (`tick_generator.cpp`)

The assignment wanted "realistic" price movements, so I implemented GBM (Geometric Brownian Motion). Honestly had to Google this - it's the formula they use in finance:

```
dS = μ*S*dt + σ*S*√dt*dW
```

Basically: `new_price = old_price + drift + random_walk`

**Parameters I chose:**
- Starting prices: random between ₹100-₹5000
- Drift (μ): -5%, 0%, or +5% (picked randomly per symbol)
- Volatility (σ): 1-6% (also random)
- Time step (dt): 0.00001 seconds (10 microseconds per tick)

**Problems I ran into:**
- Prices were exploding to trillions (had dt=0.001 when it should've been 0.00001)
- Used Box-Muller for the normal distribution - simpler than std::normal_distribution
- Had to clamp prices at ₹1 minimum (GBM can theoretically go negative)

The spread calculation is also custom - I generate bid/ask by splitting around the last traded price with some randomness.

### 3. Server (`exchange_simulator.cpp`)

This was the trickiest part. Need to:
1. Accept client connections
2. Generate ticks at exact 100K/sec rate  
3. Broadcast to all clients without blocking

**I used epoll** because select() would be too slow for 100+ file descriptors.

**Tick generation timing:**
```cpp
tick_interval = 10 microseconds  // (1/100000 seconds)
next_tick = now + tick_interval
epoll_wait(timeout_until_next_tick)
generate_tick()
broadcast()
```

This gives really precise timing - it's not just sleep(), it uses epoll timeout.

**Major bugs I fixed:**
- Clients were disconnecting randomly → turns out I wasn't reading the subscription message! Client sends subscribe, I never recv(), buffer fills, connection breaks
- Slow consumer detection was too aggressive (100 failed sends) → increased to 1000
- Had to use MSG_DONTWAIT|MSG_NOSIGNAL on send() to avoid blocking

### 4. Client Socket (`socket.cpp`)

Handles the TCP connection with retry logic. If it fails, waits with exponential backoff:
- 1st retry: 100ms
- 2nd: 200ms  
- 3rd: 400ms
- etc.

Also sets up epoll for non-blocking receives. The tricky part was handling EAGAIN correctly - had to read in a loop until buffer is empty (edge-triggered epoll requirement).

### 5. Parser (`parser.cpp`)

Zero-copy parser - just casts the byte buffer directly to structs:
```cpp
MessageHeader* hdr = (MessageHeader*)buffer;
```

**Handles TCP fragmentation** - if message arrives incomplete, I buffer it until rest arrives. Fixed 1KB buffer (way more than needed for 40-byte max message).

Also detects sequence gaps and logs them. Helps catch packet loss.

### 6. Cache (`cache.cpp`)

Lock-free cache using std::atomic. Single writer (parser thread), multiple potential readers (visualizer, maybe trading strategies later).

```cpp
std::atomic<double> best_bid;
std::atomic<uint64_t> update_count;
```

Used memory_order_release/acquire for proper synchronization. This is way faster than mutexes - atomics are basically just a fancy MOV instruction with memory fences.

**Why not just use a mutex?** At 100K updates/sec, even a cheap mutex would add 50-100ns overhead per update. Atomics are <5ns.

### 7. Latency Tracking (`latency_tracker.cpp`)

Histogram-based approach instead of storing every sample. 100 logarithmic buckets from 0-10ms.

**Why histogram?**
- Recording is O(1) - just atomic increment a bucket
- No sorting needed for percentiles  
- Fixed memory (800 bytes for 100 buckets)

**Problem I had:** Initially stored all samples in a vector and sorted for percentiles. This caused 3ms pauses when the vector hit 100K samples and had to erase 50K. Switched to fixed ring buffer, then to histogram when even that wasn't fast enough.

### 8. Visualizer (`visualizer.cpp`)

Terminal UI using ANSI escape codes. Updates every 500ms. Shows top 20 symbols by update count.

Used partial_sort instead of full sort - only need top 20, not all 500 sorted. Much faster (O(n log k) vs O(n log n)).

**Display format:**
```
Symbol    Bid      Ask      LTP      Updates
SYM42     1523.45  1524.10  1523.80  125332
```

Also shows p50/p99/p999 latency, throughput, sequence gaps.

## Performance Numbers

After all optimizations:
- **Throughput:** 100K msg/s sustained (20+ minutes stable)
- **p50 latency:** ~13μs
- **p99 latency:** ~60μs  
- **p999 latency:** ~400μs (was 3698μs before optimizations!)
- **Sequence gaps:** 0 (perfect reliability)

## Biggest Learnings

1. **TCP isn't fire-and-forget** - need to handle EAGAIN, EPIPE, connection state
2. **Epoll edge-triggered is hard** - must read until EAGAIN or you'll miss events
3. **Vector erase() is expensive** - killed my p999 latency until I switched to ring buffer
4. **clock_gettime() adds overhead** - even 100K/sec × 50ns = 5ms/sec overhead
5. **GBM math is cool** - actually generates realistic-looking price movements

## What I'd Do Differently

If I had more time:
- Separate render thread (currently blocks main loop for 2-3ms during display)
- Use DPDK for kernel bypass networking
- Implement full order book (L2 market depth)
- Add proper unit tests (only did manual testing)
- Profile with perf/VTune to find remaining bottlenecks

## Files Structure

```
src/
├── server/
│   ├── exchange_simulator.cpp  - Main server, epoll, broadcast
│   └── tick_generator.cpp      - GBM price generation
├── client/
│   ├── feed_handler.cpp        - Main client event loop
│   ├── socket.cpp              - TCP client with retry
│   ├── parser.cpp              - Zero-copy message parser
│   ├── visualizer.cpp          - Terminal UI
│   └── latency_tracker.cpp     - Histogram-based tracking
└── common/
    ├── protocol.h              - Message definitions
    └── cache.cpp               - Lock-free atomic cache
```

Total: ~2000 lines of C++. Took about 40 hours spread over 2 days.
