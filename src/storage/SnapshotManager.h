#pragma once

#include <string>
#include <unordered_map>

namespace kv {

// Persists KVStore snapshots as human-readable key=value text files.
class SnapshotManager {
public:
    explicit SnapshotManager(std::string path);

    bool save(const std::unordered_map<std::string, std::string>& data);
    std::unordered_map<std::string, std::string> load();

private:
    std::string path_;
};

}  // namespace kv
