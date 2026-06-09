#include "server/Server.h"

#include "common/Constants.h"
#include "server/ClientSession.h"

#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <memory>
#include <netinet/in.h>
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

Server::Server() : threadPool_(defaultWorkerCount()) {}

Server::~Server() {
    requestShutdown();
    threadPool_.shutdown();
    persistOnShutdown();
}

std::size_t Server::defaultWorkerCount() {
    const std::size_t hardwareThreads = std::thread::hardware_concurrency();
    return hardwareThreads == 0 ? DEFAULT_WORKER_COUNT : hardwareThreads;
}

void Server::requestShutdown() {
    const bool wasRunning = running_.exchange(false);
    if (!wasRunning) {
        return;
    }

    listenSocket_.reset();
}

void Server::persistOnShutdown() {
    bool expected = false;
    if (!persisted_.compare_exchange_strong(expected, true)) {
        return;
    }

    if (!storage_.checkpoint()) {
        std::cerr << "Warning: failed to persist snapshot on shutdown\n";
    }
}

void Server::run() {
    g_activeServer = this;

    storage_.recover();

    std::signal(SIGINT, handleShutdownSignal);
    std::signal(SIGTERM, handleShutdownSignal);

    listenSocket_.reset(::socket(AF_INET, SOCK_STREAM, 0));
    if (!listenSocket_.valid()) {
        std::cerr << "socket creation failed: " << std::strerror(errno) << '\n';
        g_activeServer = nullptr;
        return;
    }

    const int reuse = 1;
    if (::setsockopt(listenSocket_.get(), SOL_SOCKET, SO_REUSEADDR,
                     &reuse, sizeof(reuse)) < 0) {
        std::cerr << "setsockopt failed: " << std::strerror(errno) << '\n';
        g_activeServer = nullptr;
        return;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(PORT);

    if (::inet_pton(AF_INET, HOST, &address.sin_addr) <= 0) {
        std::cerr << "invalid address: " << HOST << '\n';
        g_activeServer = nullptr;
        return;
    }

    if (::bind(listenSocket_.get(),
               reinterpret_cast<sockaddr*>(&address),
               sizeof(address)) < 0) {
        std::cerr << "bind failed: " << std::strerror(errno) << '\n';
        g_activeServer = nullptr;
        return;
    }

    if (::listen(listenSocket_.get(), BACKLOG) < 0) {
        std::cerr << "listen failed: " << std::strerror(errno) << '\n';
        g_activeServer = nullptr;
        return;
    }

    std::cout << "Server listening on " << HOST << ':' << PORT << '\n';
    std::cout << "Thread pool workers: " << defaultWorkerCount() << '\n';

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
            std::cerr << "accept failed: " << std::strerror(errno) << '\n';
            continue;
        }

        std::cout << "Client connected\n";

        auto session = std::make_shared<ClientSession>(clientFd, storage_);
        threadPool_.enqueue([session]() { session->run(); });
    }

    std::cout << "Server stopped accepting clients\n";

    threadPool_.shutdown();
    persistOnShutdown();
    g_activeServer = nullptr;

    std::cout << "Server shutdown complete\n";
}

}  // namespace kv
