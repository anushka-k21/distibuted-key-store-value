#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>

namespace kv {

class TaskQueue {
public:
    using Task = std::function<void()>;

    void push(Task task);
    // Blocks until a task is available. Returns false when shut down and empty.
    bool pop(Task& task);
    void shutdown();

private:
    std::queue<Task> queue_;
    std::mutex mutex_;
    std::condition_variable not_empty_;
    bool shutdown_ = false;
};

}  // namespace kv
