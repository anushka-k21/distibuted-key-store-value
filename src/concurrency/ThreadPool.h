#pragma once

#include "concurrency/TaskQueue.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <thread>
#include <vector>

namespace kv {

class ThreadPool {
public:
    using Task = std::function<void()>;

    explicit ThreadPool(std::size_t workerCount);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void enqueue(Task task);
    void shutdown();

private:
    void workerLoop();

    TaskQueue queue_;
    std::vector<std::thread> workers_;
    std::atomic<bool> shutdown_{false};
};

}  // namespace kv
