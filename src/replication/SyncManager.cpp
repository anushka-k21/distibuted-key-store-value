#include "replication/SyncManager.h"

#include "observability/Logger.h"
#include "replication/FollowerConnection.h"
#include "storage/StorageEngine.h"

#include <sstream>
#include <string>
#include <unordered_map>

namespace kv {

SyncManager::SyncManager(StorageEngine& storage) : storage_(storage) {}

bool SyncManager::sendSnapshot(FollowerConnection& connection) {
    const std::unordered_map<std::string, std::string> data =
        storage_.exportSnapshot();

    if (!connection.sendLine("SYNC_BEGIN")) {
        Logger::error("Failed to send SYNC_BEGIN during snapshot sync");
        return false;
    }

    for (const auto& entry : data) {
        std::ostringstream line;
        line << entry.first << '=' << entry.second;
        if (!connection.sendLine(line.str())) {
            Logger::error("Failed to send snapshot entry during snapshot sync");
            return false;
        }
    }

    if (!connection.sendLine("SYNC_END")) {
        Logger::error("Failed to send SYNC_END during snapshot sync");
        return false;
    }

    std::ostringstream message;
    message << "Snapshot sync sent to follower " << connection.host() << ':'
            << connection.port() << " (" << data.size() << " entries)";
    Logger::info(message.str());
    return true;
}

}  // namespace kv
