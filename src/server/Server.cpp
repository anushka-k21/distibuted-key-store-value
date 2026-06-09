#include "server/Server.h"

#include "common/Constants.h"
#include "observability/Logger.h"
#include "protocol/Command.h"
#include "replication/ReplicationManager.h"
#include "server/ClientSession.h"
#include "server/ReplicationSession.h"

#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <memory>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <thread>

namespace kv {

namespace {

Server* g_activeServer = nullptr;

void handleShutdownSignal(int /*signal*/) {
    if (g_activeServer != nullptr) {
        g_activeServer->requestShutdown();
    }
}

}  // namespace

Server::Server(ServerConfig config)
    : config_(std::move(config)), threadPool_(defaultWorkerCount()) {}

Server::~Server() {
    requestShutdown();

    if (replicationAcceptThread_.joinable()) {
        replicationAcceptThread_.join();
    }

    if (replicationManager_) {
        replicationManager_->stop();
    }

    threadPool_.shutdown();
    persistOnShutdown();
}

std::size_t Server::defaultWorkerCount() {
    const std::size_t hardwareThreads = std::thread::hardware_concurrency();
    return hardwareThreads == 0 ? DEFAULT_WORKER_COUNT : hardwareThreads;
}

std::size_t Server::activeFollowerCount() const {
    if (!replicationManager_) {
        return 0;
    }
    return replicationManager_->connectedFollowerCount();
}

void Server::requestShutdown() {
    const bool wasRunning = running_.exchange(false);
    if (!wasRunning) {
        return;
    }

    listenSocket_.reset();
    replicationListenSocket_.reset();
}

void Server::persistOnShutdown() {
    bool expected = false;
    if (!persisted_.compare_exchange_strong(expected, true)) {
        return;
    }

    if (!storage_.checkpoint()) {
        Logger::error("Failed to persist snapshot on shutdown");
    }
}

bool Server::bindAndListen(SocketHandle& socket, int port, const char* label) {
    socket.reset(::socket(AF_INET, SOCK_STREAM, 0));
    if (!socket.valid()) {
        Logger::error(std::string(label) + " socket creation failed: " +
                      std::strerror(errno));
        return false;
    }

    const int reuse = 1;
    if (::setsockopt(socket.get(), SOL_SOCKET, SO_REUSEADDR,
                     &reuse, sizeof(reuse)) < 0) {
        Logger::error(std::string(label) + " setsockopt failed: " +
                      std::strerror(errno));
        socket.reset();
        return false;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));

    if (::inet_pton(AF_INET, config_.host.c_str(), &address.sin_addr) <= 0) {
        Logger::error("invalid address: " + config_.host);
        socket.reset();
        return false;
    }

    if (::bind(socket.get(),
               reinterpret_cast<sockaddr*>(&address),
               sizeof(address)) < 0) {
        std::ostringstream message;
        message << label << " bind failed on port " << port << ": "
                << std::strerror(errno);
        Logger::error(message.str());
        socket.reset();
        return false;
    }

    if (::listen(socket.get(), BACKLOG) < 0) {
        Logger::error(std::string(label) + " listen failed: " +
                      std::strerror(errno));
        socket.reset();
        return false;
    }

    std::ostringstream message;
    message << label << " listening on " << config_.host << ':' << port;
    Logger::info(message.str());
    return true;
}

void Server::runReplicationAcceptLoop() {
    while (running_.load()) {
        sockaddr_in peerAddress{};
        socklen_t peerLength = sizeof(peerAddress);

        const int replicationFd = ::accept(
            replicationListenSocket_.get(),
            reinterpret_cast<sockaddr*>(&peerAddress),
            &peerLength);

        if (replicationFd < 0) {
            if (!running_.load()) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            Logger::error(std::string("replication accept failed: ") +
                          std::strerror(errno));
            continue;
        }

        Logger::info("Leader replication connection accepted");

        auto session =
            std::make_shared<ReplicationSession>(replicationFd, storage_);
        threadPool_.enqueue([session]() { session->run(); });
    }

    Logger::info("Replication accept loop stopped");
}

void Server::run() {
    g_activeServer = this;

    Logger::info("Server starting");
    storage_.recover();

    if (config_.role == NodeRole::LEADER) {
        replicationManager_ = std::make_unique<ReplicationManager>(
            storage_, config_.followers);
        storage_.setReplicateCallback(
            [this](const Command& command) {
                if (replicationManager_) {
                    replicationManager_->replicate(command);
                }
            });
        replicationManager_->start();
    }

    std::signal(SIGINT, handleShutdownSignal);
    std::signal(SIGTERM, handleShutdownSignal);

    if (!bindAndListen(listenSocket_, config_.clientPort, "Client server")) {
        g_activeServer = nullptr;
        return;
    }

    if (config_.role == NodeRole::FOLLOWER) {
        if (!bindAndListen(replicationListenSocket_,
                           config_.replicationPort,
                           "Replication server")) {
            g_activeServer = nullptr;
            return;
        }

        replicationAcceptThread_ =
            std::thread(&Server::runReplicationAcceptLoop, this);
    }

    std::ostringstream startupMessage;
    startupMessage << "Node role: " << nodeRoleName(config_.role)
                   << ", thread pool workers: " << defaultWorkerCount();
    Logger::info(startupMessage.str());

    const std::size_t configuredFollowers = config_.followers.size();

    while (running_.load()) {
        sockaddr_in clientAddress{};
        socklen_t clientLength = sizeof(clientAddress);

        const int clientFd = ::accept(
            listenSocket_.get(),
            reinterpret_cast<sockaddr*>(&clientAddress),
            &clientLength);

        if (clientFd < 0) {
            if (!running_.load()) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            Logger::error(std::string("accept failed: ") + std::strerror(errno));
            continue;
        }

        auto session = std::make_shared<ClientSession>(
            clientFd,
            storage_,
            metrics_,
            config_.role,
            configuredFollowers,
            [this]() { return activeFollowerCount(); });
        threadPool_.enqueue([session]() { session->run(); });
    }

    Logger::info("Server stopped accepting clients");

    requestShutdown();

    if (replicationAcceptThread_.joinable()) {
        replicationAcceptThread_.join();
    }

    if (replicationManager_) {
        replicationManager_->stop();
    }

    threadPool_.shutdown();
    persistOnShutdown();
    g_activeServer = nullptr;

    Logger::info("Server shutdown complete");
}

}  // namespace kv
