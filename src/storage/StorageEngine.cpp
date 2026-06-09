#include "storage/StorageEngine.h"

#include "common/Constants.h"
#include "observability/Logger.h"
#include "protocol/Command.h"

#include <sstream>

namespace kv {

StorageEngine::StorageEngine()
    : snapshot_(SNAPSHOT_PATH), wal_(WAL_PATH) {}

void StorageEngine::recover() {
    const auto snapshotData = snapshot_.load();
    store_.importData(snapshotData);

    if (snapshotData.empty()) {
        Logger::warn("Snapshot file missing or empty");
    } else {
        std::ostringstream message;
        message << "Snapshot recovery complete: " << snapshotData.size()
                << " entries loaded";
        Logger::info(message.str());
    }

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

    if (applied > 0) {
        std::ostringstream message;
        message << "WAL recovery complete: " << applied << " operations replayed";
        Logger::info(message.str());
    }
}

std::size_t StorageEngine::keyCount() const {
    return store_.size();
}

bool StorageEngine::checkpoint() {
    std::lock_guard<std::mutex> lock(write_mutex_);

    const auto data = store_.exportData();
    if (!snapshot_.save(data)) {
        Logger::error("Checkpoint failed");
        return false;
    }

    wal_.truncate();

    std::ostringstream message;
    message << "Snapshot created: " << data.size() << " entries saved";
    Logger::info(message.str());
    return true;
}

void StorageEngine::setReplicateCallback(
    std::function<void(const Command&)> callback) {
    std::lock_guard<std::mutex> lock(write_mutex_);
    replicate_callback_ = std::move(callback);
}

std::unordered_map<std::string, std::string> StorageEngine::exportSnapshot()
    const {
    return store_.exportData();
}

bool StorageEngine::replaceFromSnapshot(
    const std::unordered_map<std::string, std::string>& data) {
    std::lock_guard<std::mutex> lock(write_mutex_);

    store_.importData(data);
    if (!snapshot_.save(data)) {
        return false;
    }

    wal_.truncate();

    std::ostringstream message;
    message << "Follower state replaced from snapshot: " << data.size()
            << " entries";
    Logger::info(message.str());
    return true;
}

bool StorageEngine::set(const std::string& key, const std::string& value) {
    Command replicateCommand;
    bool shouldReplicate = false;

    {
        std::lock_guard<std::mutex> lock(write_mutex_);

        // WAL must be durable before memory is modified.
        if (!wal_.appendSet(key, value)) {
            return false;
        }

        if (!store_.set(key, value)) {
            return false;
        }

        if (replicate_callback_) {
            replicateCommand = Command{CommandType::SET, key, value};
            shouldReplicate = true;
        }
    }

    if (shouldReplicate) {
        replicate_callback_(replicateCommand);
    }

    return true;
}

std::optional<std::string> StorageEngine::get(const std::string& key) const {
    return store_.get(key);
}

std::optional<bool> StorageEngine::del(const std::string& key) {
    Command replicateCommand;
    bool shouldReplicate = false;
    std::optional<bool> result;

    {
        std::lock_guard<std::mutex> lock(write_mutex_);

        if (!wal_.appendDelete(key)) {
            return std::nullopt;
        }

        result = store_.del(key);

        if (replicate_callback_) {
            replicateCommand = Command{CommandType::DEL, key, ""};
            shouldReplicate = true;
        }
    }

    if (shouldReplicate) {
        replicate_callback_(replicateCommand);
    }

    return result;
}

}  // namespace kv
