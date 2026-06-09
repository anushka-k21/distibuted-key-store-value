#include "server/ClientSession.h"

#include "protocol/Command.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <sstream>
#include <sys/socket.h>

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

bool sendAll(int socketFd, const std::string& message) {
    std::string payload = message;
    if (payload.empty() || payload.back() != '\n') {
        payload.push_back('\n');
    }

    std::size_t totalSent = 0;
    while (totalSent < payload.size()) {
        const ssize_t sent = ::send(
            socketFd,
            payload.data() + totalSent,
            payload.size() - totalSent,
            0);

        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "send failed: " << std::strerror(errno) << '\n';
            return false;
        }
        if (sent == 0) {
            return false;
        }
        totalSent += static_cast<std::size_t>(sent);
    }
    return true;
}

bool readLine(int socketFd, std::string& line) {
    line.clear();
    char ch = '\0';

    while (true) {
        const ssize_t bytesRead = ::recv(socketFd, &ch, 1, 0);
        if (bytesRead < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "recv failed: " << std::strerror(errno) << '\n';
            return false;
        }
        if (bytesRead == 0) {
            return !line.empty();
        }

        if (ch == '\n') {
            break;
        }
        if (ch != '\r') {
            line.push_back(ch);
        }
    }

    return true;
}

}  // namespace

ClientSession::ClientSession(int clientFd, StorageEngine& storage)
    : socket_(clientFd), storage_(storage) {}

std::string ClientSession::executeCommand(const std::string& rawLine) {
    if (trim(rawLine).empty()) {
        return "ERROR: Empty command";
    }

    const Command command = parser_.parse(rawLine);
    if (command.type == CommandType::INVALID) {
        std::istringstream stream(rawLine);
        std::string verb;
        stream >> verb;
        const std::string upperVerb = toUpper(verb);

        if (upperVerb == "SET" || upperVerb == "GET" ||
            upperVerb == "DEL" || upperVerb == "EXIT" ||
            upperVerb == "SAVE") {
            return "ERROR: Invalid syntax";
        }
        return "ERROR: Invalid command";
    }

    switch (command.type) {
        case CommandType::SET:
            return storage_.set(command.key, command.value)
                       ? "OK"
                       : "ERROR: Persistence failure";
        case CommandType::GET: {
            const auto value = storage_.get(command.key);
            return value.has_value() ? *value : "NOT_FOUND";
        }
        case CommandType::DEL: {
            const auto result = storage_.del(command.key);
            if (!result.has_value()) {
                return "ERROR: Persistence failure";
            }
            return *result ? "OK" : "NOT_FOUND";
        }
        case CommandType::SAVE:
            return storage_.checkpoint() ? "OK" : "ERROR: Checkpoint failed";
        case CommandType::EXIT:
            return "";
        default:
            return "ERROR: Invalid command";
    }
}

void ClientSession::run() {
    std::cout << "Client session started\n";

    while (true) {
        std::string line;
        if (!readLine(socket_.get(), line)) {
            std::cout << "Client disconnected\n";
            break;
        }

        const Command command = parser_.parse(line);
        if (command.type == CommandType::EXIT) {
            std::cout << "Client requested exit\n";
            break;
        }

        const std::string response = executeCommand(line);
        if (!sendAll(socket_.get(), response)) {
            std::cout << "Failed to send response\n";
            break;
        }
    }

    std::cout << "Client session ended\n";
}

}  // namespace kv
