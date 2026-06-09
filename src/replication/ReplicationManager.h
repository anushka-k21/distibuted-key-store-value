#pragma once

#include "common/NodeConfig.h"
#include "protocol/Command.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kv {

class FollowerConnection;
class StorageEngine;
class SyncManager;

// Leader-side replication: track followers, stream commands, reconnect on failure.
class ReplicationManager {
public:
    ReplicationManager(StorageEngine& storage,
                       std::vector<FollowerEndpoint> followers);
    ~ReplicationManager();

    ReplicationManager(const ReplicationManager&) = delete;
    ReplicationManager& operator=(const ReplicationManager&) = delete;

    void start();
    void stop();
    void replicate(const Command& command);

    [[nodiscard]] std::size_t configuredFollowerCount() const;
    [[nodiscard]] std::size_t connectedFollowerCount() const;

private:
    void maintenanceLoop();
  [[nodiscard]] static std::string commandToLine(const Command& command);

    StorageEngine& storage_;
    SyncManager syncManager_;
    std::vector<std::unique_ptr<FollowerConnection>> connections_;
    mutable std::mutex connections_mutex_;
    std::atomic<bool> running_{false};
    std::thread maintenance_thread_;
};

}  // namespace kv
