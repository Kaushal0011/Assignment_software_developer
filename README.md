# NSE Market Data Feed Handler

**Low-Latency Multi-Asset Market Data Processor for NSE Co-location***

A high-performance C++ implementation of a market data feed handler with sub-microsecond latency, featuring:
- Geometric Brownian Motion tick generation
- TCP-based binary protocol
- Lock-free concurrent data structures
- Real-time terminal visualization
- 500K+ messages/second throughput

## Quick Start

### Prerequisites

**Linux (Ubuntu/Debian):**
```bash
sudo apt update
sudo apt install cmake g++ build-essential
```

**Fedora/RHEL:**
```bash
sudo dnf install cmake gcc-c++ make
```

**Arch Linux:**
```bash
sudo pacman -S cmake gcc make
```

### Build

```bash
# Clone repository
git clone <repo-url>
cd qodeAssignment

# Build
./scripts/build.sh
```

### Run Demo

```bash
# Run server + client together
./scripts/run_demo.sh
```

Press `q` to quit the client.

### Run Separately

**Terminal 1 (Server):**
```bash
./scripts/run_server.sh
```

**Terminal 2 (Client):**
```bash
./scripts/run_client.sh
```
