#include "storage/StorageEngine.h"

#include "common/Constants.h"
#include "protocol/Command.h"

#include <iostream>

namespace kv {

StorageEngine::StorageEngine()
    : snapshot_(SNAPSHOT_PATH), wal_(WAL_PATH) {}

void StorageEngine::recover() {
    const auto snapshotData = snapshot_.load();
    store_.importData(snapshotData);
    std::cout << "Loaded snapshot: " << snapshotData.size() << " entries\n";

    const std::vector<Command> walCommands = wal_.replay();
    std::size_t applied = 0;

    for (const Command& command : walCommands) {
        if (command.type == CommandType::SET) {
            store_.set(command.key, command.value);
            ++applied;
        } else if (command.type == CommandType::DEL) {
            store_.del(command.key);
            ++applied;
        }
    }

    std::cout << "Replayed WAL: " << applied << " operations\n";
}

bool StorageEngine::checkpoint() {
    std::lock_guard<std::mutex> lock(write_mutex_);

    const auto data = store_.exportData();
    if (!snapshot_.save(data)) {
        return false;
    }

    wal_.truncate();
    std::cout << "Checkpoint complete: " << data.size() << " entries saved\n";
    return true;
}

bool StorageEngine::set(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(write_mutex_);

    // WAL must be durable before memory is modified.
    if (!wal_.appendSet(key, value)) {
        return false;
    }

    return store_.set(key, value);
}

std::optional<std::string> StorageEngine::get(const std::string& key) const {
    return store_.get(key);
}

std::optional<bool> StorageEngine::del(const std::string& key) {
    std::lock_guard<std::mutex> lock(write_mutex_);

    if (!wal_.appendDelete(key)) {
        return std::nullopt;
    }

    return store_.del(key);
}

}  // namespace kv
