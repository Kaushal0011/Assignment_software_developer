#!/bin/bash
#!/bin/bash

if [ ! -f "build/exchange_simulator" ]; then
    echo "Building first..."
    ./scripts/build.sh
fi

echo "Running latency benchmark..."
echo "This will measure end-to-end latency over 1 minute"
echo ""

# Start server
./build/exchange_simulator &
SERVER_PID=$!
sleep 2

# Run client for 60 seconds
timeout 60 ./build/feed_handler localhost 9876

# Cleanup
kill $SERVER_PID 2>/dev/null
echo "Benchmark complete." latency
