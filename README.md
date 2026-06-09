# Distributed Key-Value Store

A modular, durable key-value server written in modern C++17. Inspired by Redis, etcd, and DynamoDB — designed as a foundation for a future distributed store.

## What Is This Project?

This is a **key-value store** — a server that lets clients save and retrieve data using simple text commands over TCP (similar in spirit to Redis, but built from scratch in C++ for learning).

- You send a command like `SET name Alice` and the server stores the pair `name → Alice`.
- You send `GET name` and the server returns `Alice`.
- Data can survive restarts through **snapshots** and a **write-ahead log (WAL)**.
- The server can run as a **leader** that replicates writes to **follower** nodes.

If you are new to distributed systems, start with the [architecture guide](docs/architecture.md) — it explains every layer from the ground up.



## Architecture

```text
  Clients (nc / telnet)
         │
         ▼
      Server ── recover on start / checkpoint on shutdown
         │
         ▼
   ClientSession ──► StorageEngine
                         │
              ┌──────────┼──────────┐
              ▼          ▼          ▼
           KVStore  SnapshotManager  WALManager
                      snapshot.db      wal.log
```

See [docs/architecture.md](docs/architecture.md) for full design details.

### Directory Layout

```text
distributed-kv-store/
├── src/
│   ├── main.cpp
│   ├── server/          # Server, ClientSession
│   ├── concurrency/     # ThreadPool, TaskQueue
│   ├── protocol/        # Command types and parsing
│   ├── storage/         # KVStore, SnapshotManager, WALManager, StorageEngine
│   └── common/          # Constants, SocketHandle
├── tests/
├── docs/
├── CMakeLists.txt
└── README.md
```

**Runtime files** (created in the working directory when the server runs):

| File | Created by |
|------|------------|
| `snapshot.db` | Checkpoint, SAVE, shutdown, or follower sync |
| `wal.log` | Every SET and DEL operation |

**Build outputs** (after `make` inside `build/`):

| Binary | Purpose |
|--------|---------|
| `kv-server` | Main key-value server |
| `benchmark-client` | Standalone performance/load testing tool |

## Prerequisites

Before building, ensure you have:

| Requirement | Minimum version | Notes |
|-------------|-----------------|-------|
| C++ compiler | C++17 | `g++`, `clang++`, or MSVC with CMake |
| CMake | 3.14+ | Build system generator |
| POSIX sockets | — | Linux, macOS, or **WSL on Windows** |
| `make` | — | Or use `cmake --build` |
| `nc` (netcat) | — | Optional, for manual testing |

### Windows Setup (via WSL)

This project uses POSIX networking (`arpa/inet.h`, etc.). On Windows, use **WSL** (Windows Subsystem for Linux):

1. Install WSL and a Linux distribution (e.g. Ubuntu) from the Microsoft Store.
2. Open a WSL terminal and install build tools:

```bash
sudo apt update
sudo apt install build-essential cmake netcat-openbsd
```

3. Navigate to the project (Windows drives are mounted under `/mnt/c/`):

```bash
cd "/mnt/c/Users/Anushka/Downloads/key-value store"
```

### Linux / macOS Setup

```bash
# Ubuntu/Debian
sudo apt install build-essential cmake netcat-openbsd

# macOS (Homebrew)
brew install cmake
```

## Build Instructions

Requires C++17, CMake 3.14+, and a POSIX environment (Linux, macOS, or WSL).

```bash
mkdir build
cd build
cmake ..
make
```

Alternative using CMake's build command (works on all platforms):

```bash
mkdir build
cd build
cmake ..
cmake --build .
```

After a successful build, binaries are located at:

```text
build/kv-server
build/benchmark-client
```

To rebuild after code changes, run `make` (or `cmake --build .`) again from the `build/` directory.

## Run Instructions

**Leader (single node or with followers):**

```bash
./kv-server --leader
./kv-server --leader --followers=127.0.0.1:9091,127.0.0.1:9092
```

**Follower:**

```bash
./kv-server --follower --port=8081 --replication-port=9091
```

On startup each node loads `snapshot.db` (if present), replays `wal.log`, then listens on the configured client port. Followers also listen on the replication port for leader connections.

Press `Ctrl+C` for graceful shutdown — a final snapshot is written and the WAL is truncated.

> **Note:** Every node must be started with either `--leader` or `--follower`. The examples in the durability tests below use `./kv-server` — replace with `./kv-server --leader` when running the current version.

### CLI Options Reference

| Flag | Applies to | Default | Description |
|------|------------|---------|-------------|
| `--leader` | Required (one of) | — | Run as the write-capable leader node |
| `--follower` | Required (one of) | — | Run as a read-only replica node |
| `--port=<N>` | Both | `8080` | Client-facing TCP port |
| `--followers=<list>` | Leader | *(none)* | Comma-separated `host:port` replication endpoints |
| `--replication-port=<N>` | Follower | `9090` | Port for inbound leader replication traffic |

### Getting Started (Single Leader)

**Terminal 1 — start the server:**

```bash
cd build
./kv-server --leader
```

**Terminal 2 — connect with netcat:**

```bash
nc 127.0.0.1 8080
```

Type commands one per line:

```text
SET greeting Hello
GET greeting
INFO
EXIT
```

Expected:

```text
OK
Hello
ROLE: leader
UPTIME_SECONDS: ...
...
```

Type `EXIT` or press `Ctrl+C` in the client terminal to disconnect.

### Distributed Cluster Setup (Leader + 2 Followers)

Run three servers in separate terminals. Each follower needs a **unique** client port and replication port.

**Terminal 1 — Follower 1:**

```bash
./kv-server --follower --port=8081 --replication-port=9091
```

**Terminal 2 — Follower 2:**

```bash
./kv-server --follower --port=8082 --replication-port=9092
```

**Terminal 3 — Leader:**

```bash
./kv-server --leader --followers=127.0.0.1:9091,127.0.0.1:9092
```

**Terminal 4 — Write through the leader only:**

```bash
nc 127.0.0.1 8080
SET city Mumbai
```

**Terminal 5 — Read from a follower (may lag briefly):**

```bash
nc 127.0.0.1 8081
GET city
```

**Terminal 6 — Confirm follower rejects writes:**

```bash
nc 127.0.0.1 8081
SET x y
```

Expected: `ERROR: follower is read-only`

### Connecting to the Server

The server speaks a **line-based text protocol**. Each command is one line ending with newline (`\n`). The server responds with one or more lines of text.

| Tool | Command |
|------|---------|
| netcat | `nc 127.0.0.1 8080` |
| telnet | `telnet 127.0.0.1 8080` |
| echo (single command) | `echo "GET name" \| nc 127.0.0.1 8080` |
| benchmark client | `./benchmark-client --host=127.0.0.1 --port=8080` |

## Supported Commands

| Command | Syntax | Success Response | Notes |
|---------|--------|------------------|-------|
| SET | `SET <key> <value>` | `OK` | Logged to WAL before memory update |
| GET | `GET <key>` | `<value>` | Read-only, not logged |
| DEL | `DEL <key>` | `OK` | Logged to WAL before memory update |
| SAVE | `SAVE` | `OK` | Forces snapshot + WAL truncate |
| INFO | `INFO` | Multi-line metrics report | Runtime server statistics |
| EXIT | `EXIT` | *(connection closed)* | Not logged |

### Command Details for Beginners

- **SET** stores a value. The value can contain spaces: `SET msg hello world` stores `"hello world"`.
- **GET** retrieves a value. Returns `NOT_FOUND` if the key does not exist.
- **DEL** removes a key. Returns `NOT_FOUND` if the key did not exist.
- **SAVE** forces a disk checkpoint immediately (writes `snapshot.db`, clears `wal.log`).
- **INFO** returns a multi-line report of server metrics (uptime, request counts, storage sizes, replication status).
- **EXIT** closes the connection without a response.

## Observability

### INFO Command

Send `INFO` over any client connection to receive a runtime metrics report:

```bash
echo "INFO" | nc 127.0.0.1 8080
```

Example output:

```text
ROLE: leader
UPTIME_SECONDS: 120
CONNECTED_CLIENTS: 1
TOTAL_REQUESTS: 42
SET_REQUESTS: 10
GET_REQUESTS: 30
DEL_REQUESTS: 1
SAVE_REQUESTS: 0
INFO_REQUESTS: 1
CONFIGURED_FOLLOWERS: 2
ACTIVE_FOLLOWERS: 2
KVSTORE_KEYS: 10
WAL_SIZE_BYTES: 256
SNAPSHOT_SIZE_BYTES: 512
```

### Structured Logging

The server writes operational events to **stderr** in this format:

```text
[INFO] Server starting
[WARN] Snapshot file missing or empty
[ERROR] WAL append failed for entry: SET key value
```

Logs cover startup, shutdown, recovery, replication events, and storage failures. Individual GET requests are not logged.


## Persistence Files

| File | Purpose |
|------|---------|
| `snapshot.db` | Point-in-time `key=value` snapshot |
| `wal.log` | Append-only log of SET/DEL since last checkpoint |

## Benchmark Client

Build produces a standalone `benchmark-client` binary:

```bash
./benchmark-client --host=127.0.0.1 --port=8080 --clients=50 --requests=100000 --mode=mixed
```

Modes: `set`, `get`, `mixed` (default: 80% GET / 20% SET).

### Benchmark CLI Options

| Flag | Default | Description |
|------|---------|-------------|
| `--host=<addr>` | `127.0.0.1` | Server hostname or IP |
| `--port=<N>` | `8080` | Server client port |
| `--clients=<N>` | `10` | Number of concurrent client threads |
| `--requests=<N>` | `10000` | Total requests across all threads |
| `--mode=<mode>` | `mixed` | Workload: `set`, `get`, or `mixed` |

### Example Benchmark Session

**Terminal 1 — start server:**

```bash
./kv-server --leader
```

**Terminal 2 — run benchmark:**

```bash
./benchmark-client --host=127.0.0.1 --port=8080 --clients=20 --requests=50000 --mode=mixed
```

Example output:

```text
Benchmark Results

Mode: mixed
Clients: 20
Requests: 50000
Duration: 12.34 seconds
Throughput: 4050.00 req/sec
Average Latency: 4.85 ms
Min Latency: 0.12 ms
Max Latency: 45.67 ms
Success Rate: 100.00 %
```

## Troubleshooting

| Problem | Likely cause | Solution |
|---------|--------------|----------|
| `bind failed: Address already in use` | Port already taken | Use a different `--port` or stop the other process |
| `Node role is required` | Missing `--leader` or `--follower` | Add the appropriate flag |
| `cmake: command not found` | CMake not installed | Install CMake (see Prerequisites) |
| Build errors on Windows | POSIX headers unavailable | Build inside WSL, not native Windows CMD |
| Follower returns stale data | Async replication lag | Wait briefly, or check `INFO` on leader |
| `ERROR: follower is read-only` | Write sent to follower | Send SET/DEL to the leader port only |
| `NOT_FOUND` on GET | Key does not exist | SET the key first on the leader |

## Further Reading

- [docs/architecture.md](docs/architecture.md) — complete system design, phase-by-phase explanation, and beginner glossary

No third-party libraries — standard C++ and POSIX sockets only.
