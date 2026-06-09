#include "storage/WALManager.h"

#include "observability/Logger.h"
#include "protocol/CommandParser.h"

#include <fstream>
#include <sstream>

namespace kv {

WALManager::WALManager(std::string path) : path_(std::move(path)) {
    stream_.open(path_, std::ios::app);
    if (!stream_) {
        Logger::warn("Could not open WAL for appending: " + path_);
    }
}

bool WALManager::appendLine(const std::string& line) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (!stream_.is_open()) {
        stream_.clear();
        stream_.open(path_, std::ios::app);
        if (!stream_) {
            Logger::error("WAL append failed: could not open " + path_);
            return false;
        }
    }

    stream_ << line << '\n';
    stream_.flush();

    if (!stream_.good()) {
        Logger::error("WAL append failed for entry: " + line);
        return false;
    }

    return true;
}

bool WALManager::appendSet(const std::string& key, const std::string& value) {
    return appendLine("SET " + key + " " + value);
}

bool WALManager::appendDelete(const std::string& key) {
    return appendLine("DEL " + key);
}

std::vector<Command> WALManager::replay() {
    std::vector<Command> commands;

    std::ifstream in(path_);
    if (!in) {
        return commands;
    }

    CommandParser parser;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(in, line)) {
        ++lineNumber;
        if (line.empty()) {
            continue;
        }

        const Command command = parser.parse(line);
        if (command.type == CommandType::SET ||
            command.type == CommandType::DEL) {
            commands.push_back(command);
            continue;
        }

        std::ostringstream message;
        message << "Skipping invalid WAL line " << lineNumber << " in "
                << path_;
        Logger::warn(message.str());
    }

    return commands;
}

void WALManager::truncate() {
    std::lock_guard<std::mutex> lock(mutex_);

    if (stream_.is_open()) {
        stream_.close();
    }

    std::ofstream out(path_, std::ios::trunc);
    if (!out) {
        Logger::error("Failed to truncate WAL: " + path_);
        return;
    }
    out.close();

    stream_.open(path_, std::ios::app);
    if (!stream_) {
        Logger::warn("Could not reopen WAL after truncate: " + path_);
    }
}

}  // namespace kv
