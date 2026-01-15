# Assignment Questions - My Answers

Quick notes on the critical thinking questions from the assignment. These are things I either figured out while coding or had to debug later.

## Server Broadcasting

**Q: How do you broadcast to multiple clients without blocking?**

Used `MSG_DONTWAIT` on send(). If a client's TCP buffer is full, send() returns EAGAIN instead of blocking. I track failed sends per client and disconnect after 1000 failures (initially had it at 100 but that was too aggressive - clients kept disconnecting).

The broadcast is O(N) but that's fine for ~100 clients. For 1000+ clients I'd need thread pool or UDP multicast.

**Q: What if TCP buffer fills up?**

send() fails with EAGAIN. I count failures and disconnect slow clients. Market data is real-time - if you're 1000 messages behind, that data is worthless anyway. Better to disconnect you than slow down everyone.

**Q: Fairness vs speed?**

I chose speed. Fast clients get everything, slow clients get dropped. That's how real HFT systems work - can't let one slow client ruin latency for everyone.

## TCP Client

**Q: Why epoll edge-triggered?**

Fewer syscalls. Level-triggered fires repeatedly while data is available. Edge-triggered fires once, forces me to drain the buffer completely. For 100K msg/s, this reduces CPU usage significantly.

Had to be careful though - must read until EAGAIN or you'll miss data.

**Q: Handling EAGAIN?**

EAGAIN just means "no data right now". Return 0 bytes and try again later. Not an error. Took me a while to get this right - kept treating it as a real error and disconnecting.

**Q: If recv buffer fills?**

Client is too slow. TCP flow control kicks in, server's send() starts failing. Eventually client gets disconnected. Prevention: big buffer (4MB), fast processing, don't block in main loop.

## Parser

**Q: Buffering incomplete messages?**

Fixed 1KB buffer. When recv() returns data, I try to parse. If message is incomplete (need 40 bytes, only have 30), keep those 30 bytes and wait for next recv(). Simple state machine.

```cpp
buffer_[buffer_pos_++] = byte;
if (buffer_pos_ >= message_size) {
    parse_complete_message();
    shift_buffer();  // remove processed bytes
}
```

**Q: Sequence gaps - drop or retransmit?**

Just log them. No retransmission protocol. TCP guarantees order but not that I'll process everything (client could disconnect/reconnect). Gaps tell me I missed something.

In production you'd have NACK/retransmit or use UDP with FEC.

**Q: Out-of-order messages?**

TCP guarantees order so shouldn't happen. If I see gaps, it's because:
1. I disconnected and reconnected (missed messages while down)
2. Server restarted (sequence numbers reset)

Not implementing reordering buffer - adds complexity and latency.

**Q: Malicious large message?**

Size is in the struct, not a variable field. Largest message is 40 bytes (Quote). If someone sends garbage claiming to be 10GB, my fixed buffer just ignores it. No dynamic allocation based on untrusted input.

## Lock-Free Cache

**Q: Preventing torn reads?**

std::atomic with memory_order_acquire/release. Single writer (parser), multiple readers (visualizer).

```cpp
best_bid.store(price, std::memory_order_release);  // writer
double bid = best_bid.load(std::memory_order_acquire);  // reader
```

Acquire/release guarantees:
- Writer's updates are visible in order to reader
- No reordering across the fence
- No torn reads (8-byte double is atomic on x86_64)

**Q: Memory ordering?**

Release on write, acquire on read. Not using seq_cst because that's overkill - don't need total ordering across all cores, just writer→reader ordering.

Relaxed would be faster but risks reordering. Release/acquire is the sweet spot.

**Q: Cache line bouncing?**

Each MarketState is ~64 bytes (8 atomics × 8 bytes). That's one cache line. When writer updates, reader's cache line gets invalidated. At 100K updates/sec × 100 symbols = 10M cache invalidations/sec.

In production I'd:
- Pad to separate cache lines (waste memory for speed)
- Use RCU pattern (writer creates new copy, readers see old until updated)
- Batch updates (update 10 symbols, then publish all at once)

But for this assignment, current approach is fine.

**Q: Need RCU?**

Not really. RCU is overkill here because:
- Single writer thread (parser)
- Readers are rare (just visualizer every 500ms)
- Updates are individual fields, not whole struct

RCU makes sense when:
- Multiple writers
- Complex data structures (linked lists, trees)
- Readers need consistent snapshot of multiple fields

## Visualization

**Q: Update display without blocking parsing?**

Currently visualization DOES block - it's in the same thread as parsing. Display takes 2-3ms every 500ms. This is why p999 latency spikes to 400μs.

Better approach: separate render thread. Parser → lockless queue → render thread. But adds complexity so I kept it simple.

**Q: ncurses vs raw ANSI?**

ANSI codes. Simpler, no library dependency, good enough for this. ncurses would give you better terminal handling (resize, colors, etc.) but adds overhead.

```cpp
std::cout << "\033[2J\033[H";  // Clear screen, move to home
```

**Q: Percentage change calculation?**

Not implemented. Would need to track "start of day" price and compare:
```cpp
pct_change = ((current_price - start_price) / start_price) * 100;
```

Problem: what's "start of day" for a simulator? Would need to designate first price as baseline.

## Latency Tracking

**Q: Fast percentile calculation without sorting?**

Histogram with 100 logarithmic buckets. Recording is O(1):
```cpp
int bucket = latency_to_bucket(latency_ns);
buckets_[bucket].fetch_add(1, std::memory_order_relaxed);
```

Percentiles are approximate but fast - just walk buckets until you hit 50%/99%/99.9% of samples.

Initially I stored all samples and sorted - that caused 3ms pauses when vector hit 100K entries.

**Q: Minimizing timestamp overhead?**

Can't eliminate it - need server timestamp to calculate latency. But I can:
- Use clock_gettime() instead of std::chrono (faster)
- Sample only 1% of messages (I record all, probably should sample)
- Use TSC (rdtsc instruction) but that's not portable

At 100K msg/s, even 50ns per timestamp = 5ms overhead. That's ~0.5% CPU.

**Q: Histogram bucket granularity?**

100 buckets, logarithmic scale (each bucket is 1.1x previous). Covers 0-10ms range with fine granularity at low end (where most samples are).

Linear buckets would waste space (99% of samples under 100μs, but need buckets up to 10ms for outliers). Logarithmic gives good resolution where it matters.

## Stuff I'd Fix With More Time

1. **Separate render thread** - biggest win for p999 latency
2. **CPU pinning** - prevent scheduler from moving threads
3. **Huge pages** - reduce TLB misses  
4. **DPDK** - kernel bypass, sub-microsecond latency
5. **Proper unit tests** - only did manual testing
6. **Market replay** - record/playback for debugging
7. **Metrics export** - Prometheus or similar

## Bugs I Fixed Along The Way

- Prices exploding to trillions (wrong dt in GBM)
- Random disconnects (server not reading subscription message)
- 3ms latency spikes (vector.erase() in latency tracker)
- Client reconnect loops (port already in use from previous run)
- Sequence gaps at startup (client not ready when server sends first messages)

Probably spent 60% of time debugging, 40% writing code. That's normal I guess.
