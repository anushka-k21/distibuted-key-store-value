#include "common/NodeConfig.h"

#include "common/Constants.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace kv {

namespace {

bool parseHostPort(const std::string& token, std::string& host, int& port) {
    const auto colon = token.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon == token.size() - 1) {
        return false;
    }

    host = token.substr(0, colon);
    try {
        port = std::stoi(token.substr(colon + 1));
    } catch (const std::exception&) {
        return false;
    }

    return port > 0 && port <= 65535;
}

bool parseFollowersList(const std::string& value,
                        std::vector<FollowerEndpoint>& followers) {
    std::istringstream stream(value);
    std::string token;

    while (std::getline(stream, token, ',')) {
        if (token.empty()) {
            continue;
        }

        FollowerEndpoint endpoint;
        if (!parseHostPort(token, endpoint.host, endpoint.port)) {
            return false;
        }
        followers.push_back(endpoint);
    }

    return !followers.empty();
}

bool startsWith(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() &&
           value.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

const char* nodeRoleName(NodeRole role) {
    switch (role) {
        case NodeRole::LEADER:
            return "leader";
        case NodeRole::FOLLOWER:
            return "follower";
    }
    return "unknown";
}

void printUsage(const char* program) {
    std::cerr
        << "Usage:\n"
        << "  " << program << " --leader [--port=8080] "
        << "[--followers=host:port,host:port]\n"
        << "  " << program << " --follower [--port=8080] "
        << "[--replication-port=9090]\n";
}

ServerConfig parseServerConfig(int argc, char* argv[]) {
    ServerConfig config;
    config.host = HOST;
    config.clientPort = PORT;
    config.replicationPort = 9090;

    bool roleSet = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];

        if (arg == "--leader") {
            config.role = NodeRole::LEADER;
            roleSet = true;
            continue;
        }

        if (arg == "--follower") {
            config.role = NodeRole::FOLLOWER;
            roleSet = true;
            continue;
        }

        if (startsWith(arg, "--followers=")) {
            if (!parseFollowersList(arg.substr(12), config.followers)) {
                std::cerr << "Invalid --followers value: " << arg << '\n';
                printUsage(argv[0]);
                std::exit(1);
            }
            continue;
        }

        if (startsWith(arg, "--replication-port=")) {
            try {
                config.replicationPort = std::stoi(arg.substr(19));
            } catch (const std::exception&) {
                std::cerr << "Invalid --replication-port value: " << arg << '\n';
                printUsage(argv[0]);
                std::exit(1);
            }
            continue;
        }

        if (startsWith(arg, "--port=")) {
            try {
                config.clientPort = std::stoi(arg.substr(7));
            } catch (const std::exception&) {
                std::cerr << "Invalid --port value: " << arg << '\n';
                printUsage(argv[0]);
                std::exit(1);
            }
            continue;
        }

        std::cerr << "Unknown argument: " << arg << '\n';
        printUsage(argv[0]);
        std::exit(1);
    }

    if (!roleSet) {
        std::cerr << "Node role is required (--leader or --follower)\n";
        printUsage(argv[0]);
        std::exit(1);
    }

    if (config.role == NodeRole::LEADER && config.followers.empty()) {
        std::cerr << "Warning: leader started without configured followers\n";
    }

    return config;
}

}  // namespace kv
