**Current scope:** Phases 0–7 plus observability and benchmarking — TCP protocol, multi-client concurrency, thread-pool scheduling, snapshot persistence, write-ahead logging, leader/follower replication, follower recovery, runtime metrics (`INFO`), structured logging, and a standalone benchmark client.

## Project Overview

| Phase | Status |
|-------|--------|
| Phase 0 — Modular architecture | Complete |
| Phase 1 — Single-client TCP server | Complete |
| Phase 2 — Multi-client + thread-safe storage | Complete |
| Phase 3 — Thread pool scheduling | Complete |
| Phase 4 — Snapshot persistence | Complete |
| Phase 5 — Write-ahead logging | Complete |
| Phase 6 — Leader/follower replication | Complete |
| Phase 7 — Follower recovery (snapshot sync) | Complete |

### Complete File Structure

The repository contains the following source files and directories:

```text
key-value store/
├── CMakeLists.txt              # Build configuration (kv-server + benchmark-client)
├── README.md                   # This file — setup, usage, and testing
├── docs/
│   └── architecture.md         # Full system design (beginner-friendly)
├── tools/
│   └── benchmark_client.cpp    # Standalone load-testing client
├── tests/
│   └── .gitkeep                # Placeholder for future tests
└── src/
    ├── main.cpp                # Program entry point
    ├── common/
    │   ├── Constants.h         # Default host, port, file paths
    │   ├── NodeConfig.h        # Node role enum and CLI config parsing
    │   ├── NodeConfig.cpp
    │   ├── SocketHandle.h      # RAII wrapper for socket file descriptors
    │   ├── SocketIO.h          # Shared readLine / sendLine helpers
    │   └── SocketIO.cpp
    ├── protocol/
    │   ├── Command.h           # CommandType enum and Command struct
    │   ├── CommandParser.h     # Text command → Command parser
    │   └── CommandParser.cpp
    ├── concurrency/
    │   ├── TaskQueue.h         # Thread-safe blocking work queue
    │   ├── TaskQueue.cpp
    │   ├── ThreadPool.h        # Fixed-size worker thread pool
    │   └── ThreadPool.cpp
    ├── server/
    │   ├── Server.h            # Accept loop, shutdown, node orchestration
    │   ├── Server.cpp
    │   ├── ClientSession.h     # Per-client command loop (client port)
    │   ├── ClientSession.cpp
    │   ├── ReplicationSession.h  # Per-connection replication handler (follower)
    │   └── ReplicationSession.cpp
    ├── storage/
    │   ├── KVStore.h           # Thread-safe in-memory hash map
    │   ├── KVStore.cpp
    │   ├── SnapshotManager.h   # snapshot.db read/write
    │   ├── SnapshotManager.cpp
    │   ├── WALManager.h        # wal.log append, replay, truncate
    │   ├── WALManager.cpp
    │   ├── StorageEngine.h     # Coordinates WAL + snapshot + memory
    │   └── StorageEngine.cpp
    ├── replication/
    │   ├── ReplicationManager.h  # Leader-side follower tracking
    │   ├── ReplicationManager.cpp
    │   ├── FollowerConnection.h  # Persistent TCP to one follower
    │   ├── FollowerConnection.cpp
    │   ├── SyncManager.h       # Full snapshot transfer to followers
    │   └── SyncManager.cpp
    └── observability/
        ├── MetricsCollector.h  # Runtime counters and INFO report
        ├── MetricsCollector.cpp
        ├── Logger.h              # Structured INFO / WARN / ERROR logging
        └── Logger.cpp
```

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

### Test 6 — Replication (leader → follower)

**Terminal 1 — follower:**

```bash
./kv-server --follower --port=8081 --replication-port=9091
```

**Terminal 2 — leader:**

```bash
./kv-server --leader --followers=127.0.0.1:9091
```

**Terminal 3 — write on leader:**

```bash
nc 127.0.0.1 8080
SET replicated_key hello
```

**Terminal 4 — read on follower:**

```bash
nc 127.0.0.1 8081
GET replicated_key
```

Expected: `hello`

### Test 7 — Follower recovery after restart

1. Start leader and follower as in Test 6.
2. Write several keys on the leader.
3. Kill the follower process (`kill -9 <follower-pid>`).
4. Write more keys on the leader while follower is down.
5. Restart the follower with the same command.
6. After a few seconds (leader reconnects and sends snapshot), `GET` the new keys on the follower.

Expected: follower eventually returns the same values as the leader.



## Complete System Summary (Current State)

This section ties together everything documented above into a single view of the **fully built application**.

### What Runs When You Start the Server

| Component | Always present | Leader only | Follower only |
|-----------|---------------|-------------|---------------|
| `Server` accept loop | ✓ | ✓ | ✓ |
| `ClientSession` per connection | ✓ | ✓ | ✓ |
| `StorageEngine` (WAL + snapshot + memory) | ✓ | ✓ | ✓ |
| `MetricsCollector` + `Logger` | ✓ | ✓ | ✓ |
| `ReplicationManager` (outbound to followers) | | ✓ | |
| `ReplicationSession` (inbound from leader) | | | ✓ |

### All Supported Client Commands

| Command | Logged to WAL | Replicated | Notes |
|---------|--------------|------------|-------|
| `SET key value` | Yes | Yes (leader) | Write path |
| `GET key` | No | No | Read path |
| `DEL key` | Yes | Yes (leader) | Write path |
| `SAVE` | Truncates WAL | No | Manual checkpoint |
| `INFO` | No | No | Returns metrics report |
| `EXIT` | No | No | Closes connection |



## Overview

| Phase | Capability |
|-------|------------|
| 0 | Modular project layout |
| 1 | Single-client TCP key-value server |
| 2 | Multi-client support, thread-safe storage |
| 3 | Thread pool scheduling (replaces thread-per-client) |

Data remains in-memory only. Persistence, WAL, and replication are intentionally not implemented.

> **Historical note:** The table above describes the **Phase 0–3 baseline**. Persistence (Phase 4–5), replication (Phase 6–7), and observability were added in later phases — documented in the sections below. The current running system includes all of these capabilities.


## Extensibility Toward Future Phases

| Future feature | Extension point |
|----------------|-----------------|
| WAL / persistence | Hook inside `KVStore::set` / `del`; mutex already serializes writes |
| Snapshots | Background task enqueued on `ThreadPool` |
| Replication | Log `Command` after parse; followers apply via same `KVStore` API |
| Read replicas | Replace coarse mutex with reader-writer lock inside `KVStore` |

---

## Remaining Bottlenecks

- **Coarse-grained mutex** on the entire map limits write/read parallelism
- **Single `KVStore` instance** — all workers contend on one lock
- **Synchronous per-byte `recv`** in `ClientSession` — one thread blocked per active client even with a pool
- **Unbounded task queue** — many simultaneous connections can queue unlimited session tasks
- **No backpressure** — accept continues even if the queue grows large

These are acceptable for Phase 3 and provide clear upgrade paths for later phases.


-

## Remaining Limitations

- **Per-write flush** — high latency under write-heavy load
- **Full snapshot on checkpoint** — O(n) in key count
- **Single WAL file** — no segmented logs
- **No fsync** — `ofstream::flush()` only (OS buffer may still delay disk persistence)
- **Coarse write lock** — all writes and checkpoints serialized at `StorageEngine` level
- **Text format** — no compression or binary efficiency

---

## Future Improvements

| Improvement | Benefit |
|-------------|---------|
| Batched WAL writes | Lower flush overhead |
| `fsync` after batch | Stronger durability |
| Incremental snapshots | Faster checkpoint for large stores |
| Background checkpointing | Non-blocking SAVE |
| WAL segmentation | Easier log management at scale |

---

## Extensibility Toward Replication

| Future feature | Extension point |
|----------------|-----------------|
| Replication | Ship WAL entries or `Command` objects to followers |
| Leader node | Only leader appends to WAL; followers replay |
| Consensus | Replicate log index alongside WAL lines |
| Read replicas | Snapshot shipping + WAL streaming |

The `Command` type is reused for WAL replay — the same representation can feed a distributed log.


### Remaining Limitations (Phases 6–7)

- Fixed leader — no leader election or failover
- Async replication — leader may acknowledge before followers apply
- Full snapshot on every reconnect — O(n) transfer cost
- No replication lag metrics or heartbeats
- No quorum / majority commit
- No split-brain protection
- Single replication connection per follower (no chaining)

### Preparing for Future Consensus (Raft)

The current design intentionally mirrors log-replication building blocks:

| Current artifact | Future Raft use |
|------------------|-----------------|
| `Command` struct | Log entry payload |
| WAL on leader | Leader's replicated log |
| `ReplicationManager` | Transport layer for AppendEntries |
| `SyncManager` snapshot | InstallSnapshot RPC equivalent |
| Follower `StorageEngine` | State machine apply |

### Future Improvements

| Improvement | Benefit |
|-------------|---------|
| Incremental log shipping | Faster catch-up vs full snapshot |
| Replication acknowledgements | Know when followers have applied |
| Majority commit | Stronger durability before client ACK |
| Leader election | Automatic failover |
| Heartbeats | Detect failed leader/followers |
| Replication lag tracking | Observability and read-replica routing |

---