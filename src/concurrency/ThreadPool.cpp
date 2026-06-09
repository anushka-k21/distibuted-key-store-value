#include "concurrency/ThreadPool.h"

namespace kv {

ThreadPool::ThreadPool(std::size_t workerCount) {
    workers_.reserve(workerCount);
    for (std::size_t i = 0; i < workerCount; ++i) {
        workers_.emplace_back([this] { workerLoop(); });
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::enqueue(Task task) {
    if (shutdown_.load()) {
        return;
    }
    queue_.push(std::move(task));
}

void ThreadPool::shutdown() {
    if (shutdown_.exchange(true)) {
        return;
    }

    queue_.shutdown();

    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void ThreadPool::workerLoop() {
    while (true) {
        Task task;
        if (!queue_.pop(task)) {
            break;
        }
        task();
    }
}

}  // namespace kv
