#include "replication/FollowerConnection.h"

#include "common/SocketIO.h"
#include "observability/Logger.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>

namespace kv {

FollowerConnection::FollowerConnection(std::string host, int port)
    : host_(std::move(host)), port_(port) {}

bool FollowerConnection::connect() {
    std::lock_guard<std::mutex> lock(mutex_);

    socket_.reset(::socket(AF_INET, SOCK_STREAM, 0));
    if (!socket_.valid()) {
        return false;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port_));

    if (::inet_pton(AF_INET, host_.c_str(), &address.sin_addr) <= 0) {
        socket_.reset();
        return false;
    }

    if (::connect(socket_.get(),
                  reinterpret_cast<sockaddr*>(&address),
                  sizeof(address)) < 0) {
        socket_.reset();
        return false;
    }

    return true;
}

void FollowerConnection::disconnect() {
    std::lock_guard<std::mutex> lock(mutex_);
    socket_.reset();
}

bool FollowerConnection::isConnected() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return socket_.valid();
}

bool FollowerConnection::sendLine(const std::string& line) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!socket_.valid()) {
        return false;
    }

    if (!::kv::sendLine(socket_.get(), line)) {
        socket_.reset();
        return false;
    }

    return true;
}

}  // namespace kv
