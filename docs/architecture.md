# Architecture — Phases 0–3

## Introduction (Start Here If You Are New)

This document explains **how the entire application works**, from the first line of code to the distributed cluster. You do not need prior experience with databases or distributed systems — each concept is introduced before it is used.

### What Is a Key-Value Store?

A **key-value store** is the simplest form of database: you store data as pairs.

```text
key    →  value
"name" →  "Alice"
"city" →  "Mumbai"
```

Clients send **text commands** over a network connection (TCP). The server parses each command, performs the operation, and sends back a text response (e.g. `OK`, `Alice`, or `NOT_FOUND`).

### What Does This Application Do?

This project is a **TCP server** written in C++17 that:

1. Accepts many clients at the same time (concurrency).
2. Stores data in memory for fast access (`KVStore`).
3. Persists data to disk so it survives crashes (snapshots + WAL).
4. Replicates writes from a **leader** node to **follower** nodes.
5. Exposes runtime statistics through an `INFO` command.
6. Includes a separate **benchmark client** for load testing.

### How the Pieces Fit Together (Big Picture)

```text
                         ┌──────────────────────────────────────┐
                         │           kv-server process          │
  TCP clients ──────────►│  Server → ClientSession → StorageEngine │
  (port 8080)            │       ↘ MetricsCollector / Logger      │
                         │  ReplicationManager (leader only)      │
                         │       ↘ FollowerConnection → followers │
                         └──────────────────────────────────────┘
                                        │
                         ┌──────────────┼──────────────┐
                         ▼              ▼              ▼
                     KVStore      snapshot.db      wal.log
                   (in memory)    (on disk)        (on disk)
```

**In plain terms:**

- `Server` listens for connections and hands each one to a worker thread.
- `ClientSession` reads commands, calls the storage layer, and sends responses.
- `StorageEngine` makes sure every write is logged to disk *before* updating memory.
- On a leader, `ReplicationManager` forwards the same writes to follower machines.
- `MetricsCollector` counts requests and connections; `Logger` records important events.

### Glossary

| Term | Meaning |
|------|---------|
| **TCP** | A reliable network protocol. Clients connect to an IP address and port. |
| **Key-value pair** | A named entry: a `key` (identifier) maps to a `value` (data). |
| **WAL (Write-Ahead Log)** | An append-only file (`wal.log`) that records every write before it reaches memory. Used for crash recovery. |
| **Snapshot** | A full copy of all data written to `snapshot.db`. Faster to load than replaying a long WAL. |
| **Checkpoint** | Saving a snapshot and clearing the WAL (triggered by `SAVE`, shutdown, or follower sync). |
| **Leader** | The node that accepts client writes. The single source of truth. |
| **Follower** | A replica node that receives copied writes from the leader. Read-only for clients. |
| **Replication** | Copying SET/DEL operations from leader to followers over a separate TCP port. |
| **Thread pool** | A fixed set of worker threads that handle client sessions instead of creating unlimited threads. |
| **RAII** | C++ pattern where resources (like sockets) are automatically cleaned up when an object goes out of scope. |

### Project Module Map

| Directory | Purpose |
|-----------|---------|
| `src/main.cpp` | Entry point — parses CLI args, creates `Server`, calls `run()` |
| `src/common/` | Shared utilities: constants, socket RAII, CLI config, socket I/O helpers |
| `src/protocol/` | `Command` types and `CommandParser` (text → structured command) |
| `src/concurrency/` | `TaskQueue` and `ThreadPool` for scheduling client sessions |
| `src/server/` | `Server` (accept loop), `ClientSession` (client protocol), `ReplicationSession` (follower replication protocol) |
| `src/storage/` | `KVStore`, `WALManager`, `SnapshotManager`, `StorageEngine` |
| `src/replication/` | `ReplicationManager`, `FollowerConnection`, `SyncManager` |
| `src/observability/` | `MetricsCollector`, `Logger` |
| `tools/` | `benchmark_client.cpp` — standalone load generator (not part of the server) |

### Program Startup Sequence

When you run `./kv-server --leader`, this is what happens:

```text
1. main() parses CLI arguments (NodeConfig)
2. Server constructor creates StorageEngine, MetricsCollector, ThreadPool
3. Server::run()
      a. storage_.recover()     — load snapshot.db, replay wal.log
      b. ReplicationManager starts (leader only) — connect to followers
      c. Bind and listen on client port (default 8080)
      d. Bind replication port (follower only, default 9090)
      e. Accept loop: for each new TCP connection → enqueue ClientSession
4. On Ctrl+C (SIGINT):
      a. Stop accepting new connections
      b. Drain thread pool (finish in-flight sessions)
      c. Write final snapshot (checkpoint)
      d. Exit
```

### How a Single Request Is Processed (End-to-End)

This is the complete path for `SET name Alice` on a leader node:

```text
1. Client sends "SET name Alice\n" over TCP
2. Server accept loop already handed this socket to a thread-pool worker
3. ClientSession::run() reads the line byte-by-byte until '\n'
4. CommandParser converts the text into Command{SET, "name", "Alice"}
5. MetricsCollector increments total_requests and set_requests
6. StorageEngine::set("name", "Alice"):
      a. Lock write_mutex_
      b. Append "SET name Alice" to wal.log and flush
      c. Update KVStore in memory
      d. Unlock write_mutex_
7. ReplicationManager::replicate() sends "REPL_SET name Alice" to followers (async)
8. ClientSession sends "OK\n" back to the client
```

For `GET`, steps 6–7 are replaced by a simple memory read (no WAL, no replication).

### How to Read the Rest of This Document

The sections below are organized **by development phase** (0 through 7, plus observability). Each phase added a capability on top of the previous one:

| Phase | What was added |
|-------|----------------|
| 0 | Modular folder structure |
| 1 | TCP server with SET/GET/DEL |
| 2 | Multiple simultaneous clients |
| 3 | Thread pool instead of one thread per client |
| 4 | Snapshot persistence (`snapshot.db`) |
| 5 | Write-ahead logging (`wal.log`) and crash recovery |
| 6 | Leader/follower replication |
| 7 | Follower recovery via full snapshot sync |
| Observability | `INFO` command, metrics, logging, benchmark client |

Read sequentially if you want to understand how the system evolved, or jump to a specific phase if you already know the basics.
---

## Phase 1 Command Flow (baseline)

```text
Client → Server → CommandParser → KVStore → response
```

---

## Phase 2 Architecture — Multi-Client Support

Phase 2 introduces concurrent clients sharing one `KVStore`.

```text
                    ┌─────────────────────────────────────────┐
                    │                 Server                  │
                    │  listen socket · accept loop            │
                    └───────────────┬─────────────────────────┘
                                    │ per connection
                    ┌───────────────┼───────────────┐
                    ▼               ▼               ▼
             ClientSession    ClientSession    ClientSession
                    │               │               │
                    └───────────────┼───────────────┘
                                    ▼
                              ┌──────────┐
                              │  KVStore │  (shared, mutex-protected)
                              └──────────┘
```

### `ClientSession`

Owns a single client socket and the per-connection protocol loop:

1. Read a newline-terminated command
2. Parse via `CommandParser`
3. Execute against shared `KVStore`
4. Send response

`Server` no longer contains command execution logic.

### Thread Lifecycle (Phase 2 concept)

Originally each accepted client was scheduled on its own `std::thread`. Threads were stored and joined on shutdown — no detached threads.

### Synchronization Strategy

`KVStore` protects `std::unordered_map` with an internal `std::mutex`. Every `set`, `get`, and `del` acquires the lock inside the method.

**Why locking lives in `KVStore`:**

- Callers (`ClientSession`, future replication layers) cannot forget to lock
- Storage policy is encapsulated with the data structure
- The public API stays unchanged from Phase 1
- A future persistent backend can extend locking to cover disk I/O in one place

---

## Phase 3 Architecture — Thread Pool

Phase 3 replaces unbounded thread creation with a fixed worker pool.

```text
  Clients ──TCP──► Server (accept loop)
                        │
                        │ enqueue ClientSession::run
                        ▼
                 ┌─────────────┐
                 │  TaskQueue  │  FIFO, blocking, thread-safe
                 └──────┬──────┘
                        │ pop
          ┌─────────────┼─────────────┐
          ▼             ▼             ▼
       Worker 1      Worker 2      Worker N
          │             │             │
          └─────────────┼─────────────┘
                        ▼
                 ClientSession::run()
                        │
                        ▼
                    KVStore
```

### `TaskQueue`

- Thread-safe FIFO queue of `std::function<void()>`
- `push()` adds work and notifies one waiter
- `pop()` blocks on a condition variable when empty (no busy waiting)
- `shutdown()` sets a flag and wakes all waiters; `pop()` returns false when empty and shut down

### `ThreadPool`

- Owns N worker `std::thread`s (default: `hardware_concurrency()`, fallback: 4)
- Workers loop: wait for task → execute → repeat
- `enqueue()` submits `ClientSession::run` as a task
- `shutdown()` stops the queue, joins all workers

`ClientSession` is unchanged — only scheduling moved from per-client threads to the pool.

### Client Request Lifecycle

```text
1. Server accepts TCP connection
2. Server creates ClientSession(clientFd, store)
3. Server enqueues lambda: session->run()
4. Worker pops task from TaskQueue
5. ClientSession reads/parses/executes/sends in a loop
6. On EXIT or disconnect, session ends; socket closed via RAII
7. Worker returns to wait for next task
```

### Graceful Shutdown

Triggered by `SIGINT` / `SIGTERM` or destructor:

1. Set `running_ = false`
2. Close listen socket (unblocks `accept`)
3. Accept loop exits — no new clients
4. `ThreadPool::shutdown()` drains the queue and joins workers
5. In-flight sessions complete before workers join
6. Sockets released through `SocketHandle` RAII

No detached threads. No leaked threads or sockets.

---

## Class Rationale

| Class | Responsibility |
|-------|----------------|
| `Server` | Listen socket, accept loop, enqueue sessions, shutdown orchestration |
| `ClientSession` | Per-client protocol handling |
| `CommandParser` | Text → `Command` validation |
| `KVStore` | Thread-safe in-memory storage |
| `TaskQueue` | Blocking work queue |
| `ThreadPool` | Fixed worker threads |
| `SocketHandle` | RAII for file descriptors |

---

---

## Phase 4 Architecture — Snapshot Persistence

Phase 4 adds durable recovery across clean restarts via point-in-time snapshots.

```text
                    ┌─────────────────────────────────────┐
                    │              Server                 │
                    │  recover() on startup               │
                    │  checkpoint() on shutdown / SAVE    │
                    └──────────────────┬──────────────────┘
                                       │
                                       ▼
                              ┌─────────────────┐
                              │  StorageEngine  │
                              └────────┬────────┘
                                       │
                         ┌─────────────┴─────────────┐
                         ▼                           ▼
                  ┌─────────────┐            ┌──────────────┐
                  │   KVStore   │            │SnapshotManager│
                  │ export/import│◄──────────│ snapshot.db  │
                  └─────────────┘            └──────────────┘
```

### Snapshot Lifecycle

1. **Startup:** `SnapshotManager::load()` → `KVStore::importData()`
2. **Runtime:** writes go to memory only (no per-SET snapshot)
3. **SAVE command:** `exportData()` → `save()` → `OK`
4. **Clean shutdown:** same as SAVE — export and write `snapshot.db`

### Snapshot File Format

Human-readable `key=value` lines:

```text
name=Alice
city=Mumbai
language=C++
```

Missing file → empty store. Corrupt lines → warning logged, line skipped.

---

## Phase 5 Architecture — Write-Ahead Logging

Phase 5 adds crash recovery between snapshots via an append-only WAL.

```text
ClientSession
      │
      ▼
StorageEngine::set / del
      │
      ├──► WALManager::append*  ──► wal.log (flush)
      │
      └──► KVStore::set / del   ──► memory
```

### WAL Lifecycle

| Event | WAL behavior |
|-------|----------------|
| SET | Append `SET key value`, flush, then modify memory |
| DEL | Append `DEL key`, flush, then modify memory |
| GET / SAVE / EXIT | Not logged |
| SAVE (checkpoint) | Snapshot written, WAL truncated |
| Clean shutdown | Snapshot + WAL truncate |

### WAL File Format

```text
SET name Alice
SET city Mumbai
DEL language
```

### Recovery Flow

```text
1. Load snapshot.db  → base state
2. WALManager::replay() → vector<Command>
3. Apply SET/DEL commands in order
4. Begin serving clients
```

Example:

- Snapshot: `name=Alice`
- WAL: `SET city Mumbai`, `SET language C++`, `DEL country`
- Result: `name`, `city`, `language` present; `country` absent

### Checkpoint Flow (SAVE)

```text
1. Acquire write_mutex_
2. exportData() from KVStore
3. SnapshotManager::save()
4. WALManager::truncate()
5. Release write_mutex_
```

This is a simplified checkpoint: snapshot captures full in-memory state, WAL resets to empty.

### Thread-Safety Strategy

| Component | Synchronization |
|-----------|---------------|
| `KVStore` | Internal `mutex` on all map access |
| `WALManager` | Internal `mutex` on append/truncate (no interleaved log lines) |
| `StorageEngine` | `write_mutex_` serializes writes + checkpoint together |
| `SnapshotManager` | Called only under `write_mutex_` during checkpoint |

**WAL-before-memory rule:** `StorageEngine::set/del` holds `write_mutex_`, appends to WAL with flush, then updates `KVStore`. Memory is never modified before a successful durable log append.

### Updated Client Request Lifecycle (writes)

```text
1. Client sends SET key value
2. ClientSession parses command
3. StorageEngine::set()
4.   WAL append + flush
5.   KVStore::set()
6. Respond OK
```

---

## Durability Guarantees

| Scenario | Guarantee |
|----------|-----------|
| SET then clean shutdown | Data in snapshot |
| SET then SAVE | Data in snapshot, WAL cleared |
| SET then crash (SIGKILL) | Data recovered via WAL replay |
| SET before WAL flush succeeds | Data not in memory (no partial write) |
| Corrupt snapshot line | Skipped; valid lines still load |
| Missing snapshot | Empty store + WAL replay |

--

---

## Phase 6 Architecture — Leader/Follower Replication

Phase 6 evolves the single-node server into a fixed-topology cluster: one leader and statically configured followers. Clients connect only to the leader. Followers accept replication traffic on a dedicated port.

```text
           Clients
               │
               ▼
        +-------------+
        |   Leader    |
        +-------------+
          │       │
          ▼       ▼
   +-----------+ +-----------+
   |Follower 1 | |Follower 2 |
   +-----------+ +-----------+
```

### Node Roles

```cpp
enum class NodeRole { LEADER, FOLLOWER };
```

| Role | Client port | Replication port | Writes | Reads |
|------|-------------|------------------|--------|-------|
| Leader | `--port` (default 8080) | N/A (outbound only) | SET, DEL | GET |
| Follower | `--port` | `--replication-port` (default 9090) | Rejected | GET |

Startup examples:

```bash
./kv-server --leader --followers=127.0.0.1:9091,127.0.0.1:9092
./kv-server --follower --port=8081 --replication-port=9091
```

### Replication Modules

| Module | Responsibility |
|--------|----------------|
| `ReplicationManager` | Leader-side: track followers, send commands, reconnect |
| `FollowerConnection` | Persistent outbound TCP to one follower; auto-reconnect |
| `SyncManager` | Export leader snapshot and coordinate full-state resync |
| `ReplicationSession` | Follower-side handler for inbound replication protocol |

### Write Flow (Leader)

```text
Client SET/DEL
      │
      ▼
StorageEngine::set / del
      │
      ├──► WAL append + flush
      ├──► KVStore update
      └──► ReplicationManager::replicate(Command)   [async, no ACK wait]
                │
                └──► FollowerConnection::sendLine → each follower
```

Replication is **asynchronous**: the leader returns `OK` to the client without waiting for follower acknowledgements.

### Replication Protocol

Human-readable text lines (reuses `Command` semantics):

| Leader sends | Meaning |
|--------------|---------|
| `REPL_SET <key> <value>` | Replicated SET |
| `REPL_DEL <key>` | Replicated DEL |

Followers parse these lines and apply via `StorageEngine::set/del` — preserving WAL-before-memory ordering locally.

### Follower Client Behavior

Followers reject client writes:

```text
ERROR: follower is read-only
```

`GET`, `SAVE`, and `EXIT` remain available on the client port.

### Connection Lifecycle

1. Leader starts → `ReplicationManager::start()` connects to each configured follower replication port
2. Persistent TCP connections are maintained (`FollowerConnection`)
3. Send failure → connection closed, follower marked unhealthy
4. Background maintenance thread (2s interval) retries reconnect
5. Follower accepts leader on replication port → `ReplicationSession` runs on thread pool

### Failure Handling

| Scenario | Behavior |
|----------|----------|
| Follower offline | Leader continues; writes succeed; replication retried on reconnect |
| Send failure | Connection dropped; maintenance loop reconnects |
| Leader crash | No automatic failover (fixed leader assumed) |

---

## Phase 7 Architecture — Follower Recovery

When a follower restarts or falls behind, it receives a **full snapshot** from the leader before command streaming resumes.

### Snapshot Synchronization Protocol

```text
SYNC_BEGIN
key=value
key=value
SYNC_END
```

Leader (`SyncManager`):

1. `StorageEngine::exportSnapshot()`
2. Send `SYNC_BEGIN`
3. Send each `key=value` line
4. Send `SYNC_END`

Follower (`ReplicationSession`):

1. Receive `SYNC_BEGIN`
2. Read `key=value` lines until `SYNC_END`
3. `StorageEngine::replaceFromSnapshot()` — clear store, save snapshot, truncate WAL
4. Resume applying `REPL_SET` / `REPL_DEL` commands

### Follower Resync Flow

```text
Follower reconnects (or leader starts with stale follower)
        │
        ▼
Leader detects connection (connect succeeds)
        │
        ▼
SyncManager::sendSnapshot()
        │
        ▼
Follower replaces local state + checkpoints
        │
        ▼
Leader resumes streaming REPL_* commands
```

This is intentionally simple: **no incremental log shipping** yet. Full snapshot transfer ensures convergence after any gap.

### Consistency Model

**Eventual consistency:**

- The leader is authoritative for all writes
- Followers may lag behind the leader
- Followers eventually converge after snapshot sync + command replay
- No linearizability across nodes; no read-your-writes from followers for replicated data (followers serve GET from local state which may be stale)

### Storage Integration on Followers

All follower mutations (replicated commands and snapshot replace) go through `StorageEngine`:

```text
WAL append → flush → memory update
```

`replaceFromSnapshot` additionally persists the snapshot file and truncates the WAL so crash recovery remains correct.

### Thread Safety

| Component | Synchronization |
|-----------|-----------------|
| `ReplicationManager::replicate` | `connections_mutex_` during send |
| `FollowerConnection` | Per-connection `mutex_` on socket I/O |
| `StorageEngine` | Existing `write_mutex_` unchanged |
| `ReplicationSession` | Runs on thread pool; storage engine serializes writes |


## Observability Architecture

Operational visibility is provided through a dedicated observability layer that remains independent from storage and replication internals.

```text
ClientSession
      │
      ├──► MetricsCollector   (counters / gauges via INFO)
      │
      └──► Logger             (structured operational events)

Server
  │
  ├── owns MetricsCollector
  ├── injects metrics into ClientSession
  └── queries StorageEngine / ReplicationManager at INFO time
```

### Metrics Subsystem (`MetricsCollector`)

`MetricsCollector` maintains runtime counters and exposes a point-in-time snapshot for the `INFO` command.

| Category | Metrics |
|----------|---------|
| Server | uptime, connected clients, total requests |
| Commands | GET, SET, DEL, SAVE, INFO counts |
| Storage | key count, WAL size, snapshot size (queried at INFO time) |
| Replication | node role, configured followers, active followers |

Counters use `std::atomic` with `memory_order_relaxed` to minimize contention on the request path. Connected-client count is incremented on session start and decremented on session end via an RAII guard in `ClientSession`.

File sizes (`wal.log`, `snapshot.db`) are read with `stat()` when `INFO` is executed — not cached — so the report reflects current on-disk state.

Key count is obtained through `StorageEngine::keyCount()` (a storage query, not embedded metrics in `KVStore`). Active follower count is obtained through `ReplicationManager::connectedFollowerCount()` at INFO time.

### Logger Subsystem (`Logger`)

Lightweight structured logging with three levels:

| Level | Usage |
|-------|-------|
| `INFO` | Startup, shutdown, recovery, snapshot creation, follower connect |
| `WARN` | Missing snapshot, invalid WAL/snapshot lines, follower unavailable |
| `ERROR` | WAL append failure, snapshot write failure, bind/accept errors |

Log format: `[LEVEL] message`. Logging is mutex-protected for coherent lines. Individual GET requests are not logged.

### INFO Command Flow

```text
1. Client sends INFO
2. ClientSession parses command
3. MetricsCollector::recordCommand(INFO)
4. ClientSession::buildInfoResponse()
      ├── MetricsCollector::countersSnapshot()
      ├── StorageEngine::keyCount()
      ├── MetricsCollector::fileSizeBytes(wal.log)
      ├── MetricsCollector::fileSizeBytes(snapshot.db)
      └── ReplicationManager::connectedFollowerCount() (leader only)
5. Multi-line text response sent to client
```

Example response:

```text
ROLE: leader
UPTIME_SECONDS: 360
CONNECTED_CLIENTS: 12
TOTAL_REQUESTS: 45000
SET_REQUESTS: 10000
GET_REQUESTS: 34000
DEL_REQUESTS: 1000
SAVE_REQUESTS: 5
INFO_REQUESTS: 3
CONFIGURED_FOLLOWERS: 2
ACTIVE_FOLLOWERS: 2
KVSTORE_KEYS: 1500
WAL_SIZE_BYTES: 32768
SNAPSHOT_SIZE_BYTES: 10240
```

### Request Accounting Flow

```text
Client command received
      │
      ▼
CommandParser::parse()
      │
      ▼
MetricsCollector::recordCommand(type)   ← atomic increment
      │
      ▼
execute SET / GET / DEL / SAVE / INFO
```

`EXIT` and unparsed lines do not increment command-specific counters. Invalid syntax does not increment typed counters but still flows through `executeCommand` only when parsing fails before `recordCommand`.

### Metric Collection Thread Safety

| Data | Mechanism |
|------|-----------|
| Request counters | `std::atomic<uint64_t>` |
| Connected clients | `std::atomic<int64_t>` |
| Uptime | computed from `steady_clock` start time |
| Key count | `KVStore` internal mutex via `StorageEngine::keyCount()` |
| File sizes | `stat()` at INFO time (no lock) |
| Active followers | `ReplicationManager` connection mutex during query |

---

## Benchmark Client Architecture

The benchmark tool is a **standalone executable** (`benchmark-client`) in `tools/`. It is not embedded in the server.

```text
benchmark-client
      │
      ├── parse CLI (--host, --port, --clients, --requests, --mode)
      ├── optional key seeding (GET / mixed modes)
      ├── spawn N worker threads
      │        each: connect → send → measure latency → collect stats
      └── print aggregated results
```

### Workload Modes

| Mode | Behavior |
|------|----------|
| `set` | SET-only workload |
| `get` | GET-only (pre-seeds 1000 keys) |
| `mixed` | 80% GET / 20% SET (pre-seeds 1000 keys) |

### Benchmark Execution Flow

```text
1. Divide total requests across client threads
2. Record benchmark start time (steady_clock)
3. Each thread:
      a. Open TCP connection
      b. For each assigned request:
            - send command
            - wait for response line
            - record round-trip latency
      c. Merge local stats into global stats (mutex)
4. Join all threads
5. Record benchmark end time
6. Compute throughput, latency stats, success rate
7. Print human-readable summary
```

### Throughput Calculation

```text
throughput = successful_requests / elapsed_seconds
```

Elapsed time spans from first thread start to last thread join (wall-clock of the full benchmark).

### Latency Calculation

Per-request round-trip latency:

```text
latency = steady_clock::now() after recv − steady_clock::now() before send
```

Reported statistics: average, minimum, and maximum over all successful requests across all threads.

---

### Data Durability Model (Simple Explanation)

Think of durability in three layers:

1. **Memory (`KVStore`)** — fastest, lost on crash unless persisted.
2. **WAL (`wal.log`)** — records every recent write. On crash, replay the WAL to recover.
3. **Snapshot (`snapshot.db`)** — a full picture of all data at a point in time. On startup, load the snapshot first, then replay any WAL entries written after that snapshot.

```text
Startup:  snapshot.db  +  wal.log replay  =  current state
Write:    wal.log first  →  then memory  →  then replicate (leader)
SAVE:     snapshot.db written  →  wal.log cleared
Crash:    restart  →  load snapshot  →  replay WAL  →  serve clients
```

### Distributed Model (Simple Explanation)

```text
Clients write only to the Leader.
Leader logs locally, updates memory, and forwards commands to Followers.
Followers apply the same commands to their own storage (with their own WAL).
If a Follower falls behind or restarts, the Leader sends a full snapshot to resync.
Followers serve GET requests but reject SET/DEL from clients.
```

There is no automatic leader election — the leader is configured at startup.

### Observability Model (Simple Explanation)

- **`INFO` command** — ask the server for a live report (uptime, request counts, key count, file sizes, follower status).
- **`Logger`** — the server prints `[INFO]`, `[WARN]`, `[ERROR]` messages to stderr for operational events.
- **`benchmark-client`** — a separate program that hammers the server with requests and reports throughput and latency.

### Full Request Lifecycle Diagram (Current System)

```text
                    ┌─────────────┐
                    │   Client    │
                    │  (nc / app) │
                    └──────┬──────┘
                           │ TCP :8080
                           ▼
                    ┌─────────────┐
                    │   Server    │──── accept ────► ThreadPool
                    └─────────────┘                        │
                                                           ▼
                                                    ClientSession
                                                           │
                              ┌────────────────────────────┼────────────────────────┐
                              ▼                            ▼                        ▼
                       CommandParser              MetricsCollector              Logger
                              │
                              ▼
                       StorageEngine
                              │
              ┌───────────────┼───────────────┐
              ▼               ▼               ▼
          WALManager    SnapshotManager     KVStore
           wal.log        snapshot.db       (memory)
                              │
                              ▼ (leader writes only)
                       ReplicationManager
                              │
                    ┌─────────┴─────────┐
                    ▼                   ▼
             FollowerConnection   FollowerConnection
                    │                   │
                    ▼                   ▼
              Follower :9091      Follower :9092
           ReplicationSession   ReplicationSession
                    │                   │
                    ▼                   ▼
              StorageEngine       StorageEngine
```

### Key Design Principles

1. **Separation of concerns** — networking (`server/`), storage (`storage/`), replication (`replication/`), and observability (`observability/`) are independent modules.
2. **WAL before memory** — a write is never applied to memory until it is durably logged.
3. **Same command format everywhere** — client commands, WAL entries, and replication messages all use human-readable text derived from the `Command` struct.
4. **Injected observability** — metrics and logging are wired in at `Server` and `ClientSession` level, not embedded inside `KVStore` or `WALManager`.
5. **Standalone benchmark** — load testing is a separate binary, keeping the server focused on serving requests.
