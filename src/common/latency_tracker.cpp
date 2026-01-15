#include <cstdint>
#include <atomic>
#include <time.h>
#include <algorithm>

// Histogram-based latency tracker for low-overhead percentile calculation
class LatencyTracker {
public:
    LatencyTracker() : sample_count_(0) {
        for (int i = 0; i < NUM_BUCKETS; i++) {
            buckets_[i].store(0, std::memory_order_relaxed);
        }
    }
    
    // Record latency - uses histogram buckets for O(1) overhead
    void record(uint64_t timestamp_ns) {
        timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        uint64_t now_ns = ts.tv_sec * 1000000000ULL + ts.tv_nsec;
        
        int64_t latency_ns = now_ns - timestamp_ns;
        
        // Ignore negative latencies (clock skew) and outliers > 10ms
        if (latency_ns > 0 && latency_ns < 10000000) {
            int bucket = latency_to_bucket(latency_ns);
            buckets_[bucket].fetch_add(1, std::memory_order_relaxed);
            sample_count_.fetch_add(1, std::memory_order_relaxed);
        }
    }
    
    struct LatencyStats {
        double p50_us;
        double p99_us;
        double p999_us;
        double mean_us;
        size_t count;
    };
    
    LatencyStats get_stats() {
        uint64_t total = sample_count_.load(std::memory_order_relaxed);
        if (total == 0) {
            return {0, 0, 0, 0, 0};
        }
        
        // Calculate percentiles from histogram
        uint64_t counts[NUM_BUCKETS];
        for (int i = 0; i < NUM_BUCKETS; i++) {
            counts[i] = buckets_[i].load(std::memory_order_relaxed);
        }
        
        uint64_t cumulative = 0;
        double p50 = 0, p99 = 0, p999 = 0;
        
        for (int i = 0; i < NUM_BUCKETS; i++) {
            cumulative += counts[i];
            double percentile = 100.0 * cumulative / total;
            
            if (p50 == 0 && percentile >= 50.0) p50 = bucket_to_latency(i);
            if (p99 == 0 && percentile >= 99.0) p99 = bucket_to_latency(i);
            if (p999 == 0 && percentile >= 99.9) p999 = bucket_to_latency(i);
        }
        
        return {p50 / 1000.0, p99 / 1000.0, p999 / 1000.0, 0, total};
    }
    
    void reset() {
        sample_count_.store(0, std::memory_order_relaxed);
        for (int i = 0; i < NUM_BUCKETS; i++) {
            buckets_[i].store(0, std::memory_order_relaxed);
        }
    }

private:
    static constexpr int NUM_BUCKETS = 100;
    std::atomic<uint64_t> buckets_[NUM_BUCKETS];
    std::atomic<uint64_t> sample_count_;
    
    // Map latency (ns) to bucket index using logarithmic scale
    int latency_to_bucket(int64_t latency_ns) {
        // Logarithmic buckets: 0-1μs, 1-2μs, 2-4μs, 4-8μs, ...
        if (latency_ns < 1000) return 0;  // <1μs
        
        int bucket = 0;
        int64_t threshold = 1000;  // 1μs
        
        while (bucket < NUM_BUCKETS - 1 && latency_ns >= threshold) {
            threshold *= 1.1;  // ~10% increment for fine granularity
            bucket++;
        }
        
        return std::min(bucket, NUM_BUCKETS - 1);
    }
    
    // Get approximate latency for a bucket (midpoint in ns)
    double bucket_to_latency(int bucket) {
        if (bucket == 0) return 500;  // 0.5μs
        
        double latency = 1000;  // 1μs
        for (int i = 1; i <= bucket; i++) {
            latency *= 1.1;
        }
        return latency;
    }
};
