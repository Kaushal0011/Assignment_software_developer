#!/bin/bash
#!/bin/bash

if [ ! -f "build/feed_handler" ]; then
    echo "Building first..."
    ./scripts/build.sh
fi

HOST=${1:-localhost}
PORT=${2:-9876}

echo "Connecting to $HOST:$PORT..."
./build/feed_handler $HOST $PORT
