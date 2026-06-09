#pragma once

#include "common/SocketHandle.h"
#include "concurrency/ThreadPool.h"
#include "storage/StorageEngine.h"

#include <atomic>
#include <cstddef>

namespace kv {

class Server {
public:
    Server();
    ~Server();

    void run();
    void requestShutdown();

private:
    [[nodiscard]] static std::size_t defaultWorkerCount();
    void persistOnShutdown();

    std::atomic<bool> running_{true};
    std::atomic<bool> persisted_{false};
    SocketHandle listenSocket_;
    StorageEngine storage_;
    ThreadPool threadPool_;
};

}  // namespace kv
