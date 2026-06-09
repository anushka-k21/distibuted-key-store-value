#pragma once

#include "storage/KVStore.h"
#include "storage/SnapshotManager.h"
#include "storage/WALManager.h"

#include <mutex>
#include <optional>
#include <string>

namespace kv {

// Coordinates in-memory storage with snapshot and WAL persistence.
// Enforces WAL-before-memory ordering for writes.
class StorageEngine {
public:
    StorageEngine();

    void recover();
    bool checkpoint();

    bool set(const std::string& key, const std::string& value);
    std::optional<std::string> get(const std::string& key) const;
    // nullopt = WAL failure, true = deleted, false = key not found
    std::optional<bool> del(const std::string& key);

private:
    KVStore store_;
    SnapshotManager snapshot_;
    WALManager wal_;
    std::mutex write_mutex_;
};

}  // namespace kv
