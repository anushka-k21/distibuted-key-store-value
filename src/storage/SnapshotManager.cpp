#include "storage/SnapshotManager.h"

#include "observability/Logger.h"

#include <fstream>
#include <sstream>

namespace kv {

SnapshotManager::SnapshotManager(std::string path) : path_(std::move(path)) {}

bool SnapshotManager::save(
    const std::unordered_map<std::string, std::string>& data) {
    std::ofstream out(path_, std::ios::trunc);
    if (!out) {
        Logger::error("Failed to open snapshot for writing: " + path_);
        return false;
    }

    for (const auto& [key, value] : data) {
        out << key << '=' << value << '\n';
    }

    out.flush();
    if (!out.good()) {
        Logger::error("Failed to write snapshot: " + path_);
        return false;
    }

    return true;
}

std::unordered_map<std::string, std::string> SnapshotManager::load() {
    std::unordered_map<std::string, std::string> data;

    std::ifstream in(path_);
    if (!in) {
        return data;
    }

    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(in, line)) {
        ++lineNumber;
        if (line.empty()) {
            continue;
        }

        const std::size_t separator = line.find('=');
        if (separator == std::string::npos) {
            std::ostringstream message;
            message << "Skipping invalid snapshot line " << lineNumber
                    << " in " << path_;
            Logger::warn(message.str());
            continue;
        }

        const std::string key = line.substr(0, separator);
        const std::string value = line.substr(separator + 1);
        if (key.empty()) {
            std::cerr << "Warning: skipping empty key on line "
                      << lineNumber << " in " << path_ << '\n';
            continue;
        }

        data[key] = value;
    }

    return data;
}

}  // namespace kv
