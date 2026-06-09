#pragma once

#include "common/NodeConfig.h"
#include "common/SocketHandle.h"
#include "observability/MetricsCollector.h"
#include "protocol/CommandParser.h"
#include "storage/StorageEngine.h"

#include <functional>
#include <string>

namespace kv {

// Handles protocol processing for a single connected client.
class ClientSession {
public:
    using ActiveFollowersProvider = std::function<std::size_t()>;

    ClientSession(int clientFd,
                  StorageEngine& storage,
                  MetricsCollector& metrics,
                  NodeRole role,
                  std::size_t configuredFollowers,
                  ActiveFollowersProvider activeFollowers);

    void run();

private:
    std::string executeCommand(const std::string& rawLine);
    std::string buildInfoResponse();

    SocketHandle socket_;
    StorageEngine& storage_;
    MetricsCollector& metrics_;
    NodeRole role_;
    std::size_t configuredFollowers_;
    ActiveFollowersProvider activeFollowers_;
    CommandParser parser_;
};

}  // namespace kv
