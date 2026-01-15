#!/bin/bash
#!/bin/bash

if [ ! -f "build/exchange_simulator" ]; then
    echo "Building first..."
    ./scripts/build.sh
fi

echo "Starting Exchange Simulator on port 9876..."
./build/exchange_simulator
