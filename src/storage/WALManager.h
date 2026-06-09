#pragma once

#include "protocol/Command.h"

#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace kv {

// Append-only write-ahead log for durable SET and DEL operations.
class WALManager {
public:
    explicit WALManager(std::string path);

    bool appendSet(const std::string& key, const std::string& value);
    bool appendDelete(const std::string& key);
    std::vector<Command> replay();
    void truncate();

private:
    bool appendLine(const std::string& line);

    std::string path_;
    std::mutex mutex_;
    std::ofstream stream_;
};

}  // namespace kv
