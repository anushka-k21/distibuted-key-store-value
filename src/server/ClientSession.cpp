#include "server/ClientSession.h"

#include "common/Constants.h"
#include "common/SocketIO.h"
#include "observability/MetricsCollector.h"
#include "protocol/Command.h"

#include <algorithm>
#include <cctype>
#include <sstream>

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

struct ClientConnectionGuard {
    MetricsCollector& metrics;

    explicit ClientConnectionGuard(MetricsCollector& collector)
        : metrics(collector) {
        metrics.onClientConnected();
    }

    ~ClientConnectionGuard() {
        metrics.onClientDisconnected();
    }
};

}  // namespace

ClientSession::ClientSession(int clientFd,
                             StorageEngine& storage,
                             MetricsCollector& metrics,
                             NodeRole role,
                             std::size_t configuredFollowers,
                             ActiveFollowersProvider activeFollowers)
    : socket_(clientFd),
      storage_(storage),
      metrics_(metrics),
      role_(role),
      configuredFollowers_(configuredFollowers),
      activeFollowers_(std::move(activeFollowers)) {}

std::string ClientSession::buildInfoResponse() {
    const std::size_t activeFollowers =
        activeFollowers_ ? activeFollowers_() : 0;

    return metrics_.formatInfoReport(
        role_,
        storage_.keyCount(),
        MetricsCollector::fileSizeBytes(WAL_PATH),
        MetricsCollector::fileSizeBytes(SNAPSHOT_PATH),
        configuredFollowers_,
        activeFollowers);
}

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
            upperVerb == "SAVE" || upperVerb == "INFO") {
            return "ERROR: Invalid syntax";
        }
        return "ERROR: Invalid command";
    }

    metrics_.recordCommand(command.type);

    if (role_ == NodeRole::FOLLOWER &&
        (command.type == CommandType::SET ||
         command.type == CommandType::DEL)) {
        return "ERROR: follower is read-only";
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
        case CommandType::INFO:
            return buildInfoResponse();
        case CommandType::EXIT:
            return "";
        default:
            return "ERROR: Invalid command";
    }
}

void ClientSession::run() {
    const ClientConnectionGuard connectionGuard(metrics_);

    while (true) {
        std::string line;
        if (!readLine(socket_.get(), line)) {
            break;
        }

        const Command command = parser_.parse(line);
        if (command.type == CommandType::EXIT) {
            break;
        }

        const std::string response = executeCommand(line);
        if (!sendLine(socket_.get(), response)) {
            break;
        }
    }
}

}  // namespace kv
