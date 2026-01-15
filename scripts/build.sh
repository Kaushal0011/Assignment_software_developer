#!/bin/bash
#!/bin/bash

mkdir -p build
cd build
cmake ..
make -j$(nproc)

echo "Build complete!"
echo "Server: ./build/exchange_simulator"
echo "Client: ./build/feed_handler"
