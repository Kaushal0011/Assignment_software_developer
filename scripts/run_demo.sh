#!/bin/bash

if [ ! -f "build/exchange_simulator" ]; then
    echo "Building first..."
    ./scripts/build.sh
fi

echo "Starting demo (server + client)..."
echo ""

# Start server in background
./build/exchange_simulator &
SERVER_PID=$!

echo "Server started (PID: $SERVER_PID)"
sleep 2

# Start client
echo "Starting client..."
./build/feed_handler localhost 9876

# Cleanup
kill $SERVER_PID 2>/dev/null
echo "Demo stopped."
