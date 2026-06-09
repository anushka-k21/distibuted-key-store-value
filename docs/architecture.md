# Architecture — Phases 0–3

## Overview

| Phase | Capability |
|-------|------------|
| 0 | Modular project layout |
| 1 | Single-client TCP key-value server |
| 2 | Multi-client support, thread-safe storage |
| 3 | Thread pool scheduling (replaces thread-per-client) |

Data remains in-memory only. Persistence, WAL, and replication are intentionally not implemented.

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

---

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
