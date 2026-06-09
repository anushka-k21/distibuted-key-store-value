#pragma once

#include "common/SocketHandle.h"

#include <mutex>
#include <string>

namespace kv {

// Persistent outbound TCP connection from leader to a follower replication port.
class FollowerConnection {
public:
    FollowerConnection(std::string host, int port);

    bool connect();
    void disconnect();

    [[nodiscard]] bool isConnected() const;
    bool sendLine(const std::string& line);

    [[nodiscard]] const std::string& host() const { return host_; }
    [[nodiscard]] int port() const { return port_; }

private:
    std::string host_;
    int port_;
    SocketHandle socket_;
    mutable std::mutex mutex_;
};

}  // namespace kv
