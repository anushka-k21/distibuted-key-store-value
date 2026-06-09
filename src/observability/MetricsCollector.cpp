#include "observability/MetricsCollector.h"

#include "common/Constants.h"
#include "common/NodeConfig.h"

#include <sstream>
#include <sys/stat.h>

namespace kv {

MetricsCollector::MetricsCollector() : start_time_(Clock::now()) {}

void MetricsCollector::onClientConnected() {
    connected_clients_.fetch_add(1, std::memory_order_relaxed);
}

void MetricsCollector::onClientDisconnected() {
    connected_clients_.fetch_sub(1, std::memory_order_relaxed);
}

void MetricsCollector::recordCommand(CommandType type) {
    total_requests_.fetch_add(1, std::memory_order_relaxed);

    switch (type) {
        case CommandType::SET:
            set_requests_.fetch_add(1, std::memory_order_relaxed);
            break;
        case CommandType::GET:
            get_requests_.fetch_add(1, std::memory_order_relaxed);
            break;
        case CommandType::DEL:
            del_requests_.fetch_add(1, std::memory_order_relaxed);
            break;
        case CommandType::SAVE:
            save_requests_.fetch_add(1, std::memory_order_relaxed);
            break;
        case CommandType::INFO:
            info_requests_.fetch_add(1, std::memory_order_relaxed);
            break;
        default:
            break;
    }
}

MetricsSnapshot MetricsCollector::countersSnapshot() const {
    MetricsSnapshot snapshot;
    snapshot.uptime_seconds = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(Clock::now() -
                                                         start_time_)
            .count());
    snapshot.connected_clients =
        connected_clients_.load(std::memory_order_relaxed);
    snapshot.total_requests = total_requests_.load(std::memory_order_relaxed);
    snapshot.set_requests = set_requests_.load(std::memory_order_relaxed);
    snapshot.get_requests = get_requests_.load(std::memory_order_relaxed);
    snapshot.del_requests = del_requests_.load(std::memory_order_relaxed);
    snapshot.save_requests = save_requests_.load(std::memory_order_relaxed);
    snapshot.info_requests = info_requests_.load(std::memory_order_relaxed);
    return snapshot;
}

std::uint64_t MetricsCollector::fileSizeBytes(const char* path) {
    struct stat fileStat {};
    if (::stat(path, &fileStat) != 0) {
        return 0;
    }
    return static_cast<std::uint64_t>(fileStat.st_size);
}

std::string MetricsCollector::formatInfoReport(
    NodeRole role,
    std::size_t keyCount,
    std::uint64_t walSizeBytes,
    std::uint64_t snapshotSizeBytes,
    std::size_t configuredFollowers,
    std::size_t activeFollowers) const {
    const MetricsSnapshot counters = countersSnapshot();

    std::ostringstream report;
    report << "ROLE: " << nodeRoleName(role) << '\n'
           << "UPTIME_SECONDS: " << counters.uptime_seconds << '\n'
           << "CONNECTED_CLIENTS: " << counters.connected_clients << '\n'
           << "TOTAL_REQUESTS: " << counters.total_requests << '\n'
           << "SET_REQUESTS: " << counters.set_requests << '\n'
           << "GET_REQUESTS: " << counters.get_requests << '\n'
           << "DEL_REQUESTS: " << counters.del_requests << '\n'
           << "SAVE_REQUESTS: " << counters.save_requests << '\n'
           << "INFO_REQUESTS: " << counters.info_requests << '\n'
           << "CONFIGURED_FOLLOWERS: " << configuredFollowers << '\n'
           << "ACTIVE_FOLLOWERS: " << activeFollowers << '\n'
           << "KVSTORE_KEYS: " << keyCount << '\n'
           << "WAL_SIZE_BYTES: " << walSizeBytes << '\n'
           << "SNAPSHOT_SIZE_BYTES: " << snapshotSizeBytes;

    return report.str();
}

}  // namespace kv
