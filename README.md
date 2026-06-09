# Distributed Key-Value Store

A modular, durable key-value server written in modern C++17. Inspired by Redis, etcd, and DynamoDB — designed as a foundation for a future distributed store.

**Current scope:** Phases 0–5 — TCP protocol, multi-client concurrency, thread-pool scheduling, snapshot persistence, and write-ahead logging.

## Project Overview

| Phase | Status |
|-------|--------|
| Phase 0 — Modular architecture | Complete |
| Phase 1 — Single-client TCP server | Complete |
| Phase 2 — Multi-client + thread-safe storage | Complete |
| Phase 3 — Thread pool scheduling | Complete |
| Phase 4 — Snapshot persistence | Complete |
| Phase 5 — Write-ahead logging | Complete |
| Future — Replication, consensus | Not implemented |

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

## Build Instructions

Requires C++17, CMake 3.14+, and a POSIX environment (Linux, macOS, or WSL).

```bash
mkdir build
cd build
cmake ..
make
```

## Run Instructions

```bash
./kv-server
```

On startup the server loads `snapshot.db` (if present), replays `wal.log`, then listens on `127.0.0.1:8080`.

Press `Ctrl+C` for graceful shutdown — a final snapshot is written and the WAL is truncated.

## Supported Commands

| Command | Syntax | Success Response | Notes |
|---------|--------|------------------|-------|
| SET | `SET <key> <value>` | `OK` | Logged to WAL before memory update |
| GET | `GET <key>` | `<value>` | Read-only, not logged |
| DEL | `DEL <key>` | `OK` | Logged to WAL before memory update |
| SAVE | `SAVE` | `OK` | Forces snapshot + WAL truncate |
| EXIT | `EXIT` | *(connection closed)* | Not logged |

## Durability Testing

### Test 1 — Crash recovery via WAL

**Terminal 1:**

```bash
./kv-server
```

**Terminal 2:**

```bash
nc 127.0.0.1 8080
```

```text
SET name Alice
```

Kill the server without graceful shutdown (simulate crash):

```bash
kill -9 <server-pid>
```

Restart the server and connect:

```bash
./kv-server
nc 127.0.0.1 8080
```

```text
GET name
```

Expected: `Alice` (recovered from `wal.log`)

### Test 2 — Snapshot recovery

```bash
nc 127.0.0.1 8080
```

```text
SET city Mumbai
SAVE
```

Restart server (graceful `Ctrl+C` or new start):

```bash
./kv-server
nc 127.0.0.1 8080
```

```text
GET city
```

Expected: `Mumbai` (from `snapshot.db`; WAL is empty after SAVE)

### Test 3 — Concurrent writers

Open multiple terminals with `nc 127.0.0.1 8080` and issue concurrent SET operations. Inspect `wal.log` — each entry should be a complete line with no interleaved corruption.

### Test 4 — Large WAL replay

```bash
for i in $(seq 1 1000); do
  echo "SET key$i value$i"
done | nc 127.0.0.1 8080
```

Kill server, restart, then verify:

```bash
echo "GET key500" | nc 127.0.0.1 8080
```

Expected: `value500`

### Test 5 — Cross-client shared state (regression)

**Terminal 2:** `SET language C++`  
**Terminal 3:** `GET language`  
Expected: `C++`

## Persistence Files

| File | Purpose |
|------|---------|
| `snapshot.db` | Point-in-time `key=value` snapshot |
| `wal.log` | Append-only log of SET/DEL since last checkpoint |

No third-party libraries — standard C++ and POSIX sockets only.
