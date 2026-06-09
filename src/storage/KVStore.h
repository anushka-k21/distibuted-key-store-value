#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace kv {

class KVStore {
public:
    bool set(const std::string& key, const std::string& value);
    std::optional<std::string> get(const std::string& key) const;
    bool del(const std::string& key);

    [[nodiscard]] std::size_t size() const;

    std::unordered_map<std::string, std::string> exportData() const;
    void importData(const std::unordered_map<std::string, std::string>& data);

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::string> data_;
};

}  // namespace kv
