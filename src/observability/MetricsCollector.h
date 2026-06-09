#pragma once

#include "common/NodeConfig.h"
#include "protocol/Command.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

namespace kv {

struct MetricsSnapshot {
    std::uint64_t uptime_seconds = 0;
    std::int64_t connected_clients = 0;
    std::uint64_t total_requests = 0;
    std::uint64_t set_requests = 0;
    std::uint64_t get_requests = 0;
    std::uint64_t del_requests = 0;
    std::uint64_t save_requests = 0;
    std::uint64_t info_requests = 0;
    std::size_t kvstore_keys = 0;
    std::uint64_t wal_size_bytes = 0;
    std::uint64_t snapshot_size_bytes = 0;
    NodeRole role = NodeRole::LEADER;
    std::size_t configured_followers = 0;
    std::size_t active_followers = 0;
};

class MetricsCollector {
public:
    MetricsCollector();

    void onClientConnected();
    void onClientDisconnected();
    void recordCommand(CommandType type);

    [[nodiscard]] MetricsSnapshot countersSnapshot() const;

    [[nodiscard]] std::string formatInfoReport(
        NodeRole role,
        std::size_t keyCount,
        std::uint64_t walSizeBytes,
        std::uint64_t snapshotSizeBytes,
        std::size_t configuredFollowers,
        std::size_t activeFollowers) const;

    [[nodiscard]] static std::uint64_t fileSizeBytes(const char* path);

private:
    using Clock = std::chrono::steady_clock;

    Clock::time_point start_time_;
    std::atomic<std::int64_t> connected_clients_{0};
    std::atomic<std::uint64_t> total_requests_{0};
    std::atomic<std::uint64_t> set_requests_{0};
    std::atomic<std::uint64_t> get_requests_{0};
    std::atomic<std::uint64_t> del_requests_{0};
    std::atomic<std::uint64_t> save_requests_{0};
    std::atomic<std::uint64_t> info_requests_{0};
};

}  // namespace kv
