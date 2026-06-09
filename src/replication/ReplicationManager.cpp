#include "replication/ReplicationManager.h"

#include "observability/Logger.h"
#include "replication/FollowerConnection.h"
#include "replication/SyncManager.h"
#include "storage/StorageEngine.h"

#include <chrono>
#include <sstream>
#include <utility>

namespace kv {

ReplicationManager::ReplicationManager(StorageEngine& storage,
                                       std::vector<FollowerEndpoint> followers)
    : storage_(storage),
      syncManager_(storage_) {
    connections_.reserve(followers.size());
    for (const FollowerEndpoint& endpoint : followers) {
        connections_.push_back(
            std::make_unique<FollowerConnection>(endpoint.host, endpoint.port));
    }
}

ReplicationManager::~ReplicationManager() {
    stop();
}

void ReplicationManager::start() {
    if (running_.exchange(true)) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        for (const auto& connection : connections_) {
            if (connection->connect()) {
                syncManager_.sendSnapshot(*connection);
            } else {
                std::ostringstream message;
                message << "Follower unavailable at startup: "
                        << connection->host() << ':' << connection->port();
                Logger::warn(message.str());
            }
        }
    }

    maintenance_thread_ = std::thread(&ReplicationManager::maintenanceLoop, this);
}

void ReplicationManager::stop() {
    if (!running_.exchange(false)) {
        return;
    }

    if (maintenance_thread_.joinable()) {
        maintenance_thread_.join();
    }

    std::lock_guard<std::mutex> lock(connections_mutex_);
    for (const auto& connection : connections_) {
        connection->disconnect();
    }
}

std::string ReplicationManager::commandToLine(const Command& command) {
    switch (command.type) {
        case CommandType::SET:
            return "REPL_SET " + command.key + " " + command.value;
        case CommandType::DEL:
            return "REPL_DEL " + command.key;
        default:
            return "";
    }
}

std::size_t ReplicationManager::configuredFollowerCount() const {
    std::lock_guard<std::mutex> lock(connections_mutex_);
    return connections_.size();
}

std::size_t ReplicationManager::connectedFollowerCount() const {
    std::lock_guard<std::mutex> lock(connections_mutex_);
    std::size_t count = 0;
    for (const auto& connection : connections_) {
        if (connection->isConnected()) {
            ++count;
        }
    }
    return count;
}

void ReplicationManager::replicate(const Command& command) {
    if (command.type != CommandType::SET &&
        command.type != CommandType::DEL) {
        return;
    }

    const std::string line = commandToLine(command);
    if (line.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(connections_mutex_);
    for (const auto& connection : connections_) {
        if (!connection->sendLine(line)) {
            std::ostringstream message;
            message << "Follower disconnected: " << connection->host() << ':'
                    << connection->port();
            Logger::warn(message.str());
        }
    }
}

void ReplicationManager::maintenanceLoop() {
    using namespace std::chrono_literals;

    while (running_.load()) {
        {
            std::lock_guard<std::mutex> lock(connections_mutex_);
            for (const auto& connection : connections_) {
                if (connection->isConnected()) {
                    continue;
                }

                if (connection->connect()) {
                    std::ostringstream message;
                    message << "Follower connected: " << connection->host()
                            << ':' << connection->port();
                    Logger::info(message.str());
                    syncManager_.sendSnapshot(*connection);
                }
            }
        }

        std::this_thread::sleep_for(2s);
    }
}

}  // namespace kv
