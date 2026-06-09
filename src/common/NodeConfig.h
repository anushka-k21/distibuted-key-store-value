#pragma once

#include <string>
#include <vector>

namespace kv {

enum class NodeRole {
    LEADER,
    FOLLOWER
};

struct FollowerEndpoint {
    std::string host;
    int port = 0;
};

struct ServerConfig {
    NodeRole role = NodeRole::LEADER;
    std::string host = "127.0.0.1";
    int clientPort = 8080;
    int replicationPort = 9090;
    std::vector<FollowerEndpoint> followers;
};

ServerConfig parseServerConfig(int argc, char* argv[]);
void printUsage(const char* program);

const char* nodeRoleName(NodeRole role);

}  // namespace kv
