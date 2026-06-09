#include "storage/WALManager.h"

#include "protocol/CommandParser.h"

#include <fstream>
#include <iostream>

namespace kv {

WALManager::WALManager(std::string path) : path_(std::move(path)) {
    stream_.open(path_, std::ios::app);
    if (!stream_) {
        std::cerr << "Warning: could not open WAL for appending: " << path_
                  << '\n';
    }
}

bool WALManager::appendLine(const std::string& line) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (!stream_.is_open()) {
        stream_.clear();
        stream_.open(path_, std::ios::app);
        if (!stream_) {
            std::cerr << "Failed to open WAL: " << path_ << '\n';
            return false;
        }
    }

    stream_ << line << '\n';
    stream_.flush();

    if (!stream_.good()) {
        std::cerr << "Failed to append WAL entry: " << line << '\n';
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

        std::cerr << "Warning: skipping invalid WAL line " << lineNumber
                  << " in " << path_ << '\n';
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
        std::cerr << "Failed to truncate WAL: " << path_ << '\n';
        return;
    }
    out.close();

    stream_.open(path_, std::ios::app);
    if (!stream_) {
        std::cerr << "Warning: could not reopen WAL after truncate: " << path_
                  << '\n';
    }
}

}  // namespace kv
