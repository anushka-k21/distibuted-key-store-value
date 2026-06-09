#include "server/ReplicationSession.h"

#include "common/SocketIO.h"
#include "protocol/Command.h"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>

namespace kv {

namespace {

std::string trim(const std::string& input) {
    const auto start = std::find_if_not(
        input.begin(), input.end(),
        [](unsigned char ch) { return std::isspace(ch); });

    const auto end = std::find_if_not(
        input.rbegin(), input.rend(),
        [](unsigned char ch) { return std::isspace(ch); }).base();

    if (start >= end) {
        return "";
    }
    return std::string(start, end);
}

std::string toUpper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::toupper(ch));
                   });
    return value;
}

}  // namespace

ReplicationSession::ReplicationSession(int socketFd, StorageEngine& storage)
    : socket_(socketFd), storage_(storage) {}

bool ReplicationSession::handleSnapshotSync() {
    std::unordered_map<std::string, std::string> data;

    while (true) {
        std::string line;
        if (!readLine(socket_.get(), line)) {
            std::cerr << "Snapshot sync interrupted\n";
            return false;
        }

        if (line == "SYNC_END") {
            break;
        }

        const auto separator = line.find('=');
        if (separator == std::string::npos || separator == 0) {
            std::cerr << "Skipping invalid snapshot line: " << line << '\n';
            continue;
        }

        const std::string key = line.substr(0, separator);
        const std::string value = line.substr(separator + 1);
        data[key] = value;
    }

    if (!storage_.replaceFromSnapshot(data)) {
        std::cerr << "Failed to apply snapshot on follower\n";
        return false;
    }

    std::cout << "Follower snapshot sync complete: " << data.size()
              << " entries\n";
    return true;
}

bool ReplicationSession::applyReplicationLine(const std::string& line) {
    std::istringstream stream(line);
    std::string verb;
    stream >> verb;
    const std::string command = toUpper(verb);

    if (command == "REPL_SET") {
        std::string key;
        stream >> key;
        if (key.empty()) {
            std::cerr << "Invalid REPL_SET: " << line << '\n';
            return true;
        }

        std::string value;
        std::getline(stream, value);
        value = trim(value);
        if (value.empty()) {
            std::cerr << "Invalid REPL_SET value: " << line << '\n';
            return true;
        }

        if (!storage_.set(key, value)) {
            std::cerr << "Follower failed to apply REPL_SET for key: " << key
                      << '\n';
        }
        return true;
    }

    if (command == "REPL_DEL") {
        std::string key;
        stream >> key;
        std::string extra;
        stream >> extra;
        if (key.empty() || !extra.empty()) {
            std::cerr << "Invalid REPL_DEL: " << line << '\n';
            return true;
        }

        const auto result = storage_.del(key);
        if (!result.has_value()) {
            std::cerr << "Follower failed to apply REPL_DEL for key: " << key
                      << '\n';
        }
        return true;
    }

    std::cerr << "Unknown replication command: " << line << '\n';
    return true;
}

void ReplicationSession::run() {
    std::cout << "Replication session started\n";

    while (true) {
        std::string line;
        if (!readLine(socket_.get(), line)) {
            std::cout << "Replication connection closed\n";
            break;
        }

        if (line == "SYNC_BEGIN") {
            handleSnapshotSync();
            continue;
        }

        applyReplicationLine(line);
    }

    std::cout << "Replication session ended\n";
}

}  // namespace kv
