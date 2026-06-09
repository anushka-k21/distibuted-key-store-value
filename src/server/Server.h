#pragma once

#include "common/NodeConfig.h"
#include "common/SocketHandle.h"
#include "concurrency/ThreadPool.h"
#include "observability/MetricsCollector.h"
#include "storage/StorageEngine.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <thread>

namespace kv {

class ReplicationManager;

class Server {
public:
    explicit Server(ServerConfig config);
    ~Server();

    void run();
    void requestShutdown();

private:
    [[nodiscard]] static std::size_t defaultWorkerCount();
    void persistOnShutdown();
    bool bindAndListen(SocketHandle& socket, int port, const char* label);
    void runReplicationAcceptLoop();
    [[nodiscard]] std::size_t activeFollowerCount() const;

    ServerConfig config_;
    std::atomic<bool> running_{true};
    std::atomic<bool> persisted_{false};
    SocketHandle listenSocket_;
    SocketHandle replicationListenSocket_;
    StorageEngine storage_;
    MetricsCollector metrics_;
    ThreadPool threadPool_;
    std::unique_ptr<ReplicationManager> replicationManager_;
    std::thread replicationAcceptThread_;
};

}  // namespace kv
