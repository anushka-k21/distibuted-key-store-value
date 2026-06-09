#pragma once

#include "protocol/Command.h"
#include "storage/KVStore.h"
#include "storage/SnapshotManager.h"
#include "storage/WALManager.h"

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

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

    [[nodiscard]] std::size_t keyCount() const;

    std::unordered_map<std::string, std::string> exportSnapshot() const;
    bool replaceFromSnapshot(
        const std::unordered_map<std::string, std::string>& data);

    void setReplicateCallback(std::function<void(const Command&)> callback);

private:
    KVStore store_;
    SnapshotManager snapshot_;
    WALManager wal_;
    std::mutex write_mutex_;
    std::function<void(const Command&)> replicate_callback_;
};

}  // namespace kv
