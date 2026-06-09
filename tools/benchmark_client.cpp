#include <arpa/inet.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <mutex>
#include <netinet/in.h>
#include <chrono>
#include <random>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

enum class BenchmarkMode {
    SET,
    GET,
    MIXED
};

struct BenchmarkConfig {
    std::string host = "127.0.0.1";
    int port = 8080;
    int clients = 10;
    int requests = 10000;
    BenchmarkMode mode = BenchmarkMode::MIXED;
};

struct ThreadResult {
    std::uint64_t completed = 0;
    std::uint64_t successful = 0;
    std::vector<double> latencies_ms;
};

struct GlobalStats {
    std::mutex mutex;
    std::uint64_t completed = 0;
    std::uint64_t successful = 0;
    std::vector<double> latencies_ms;
};

bool startsWith(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() &&
           value.compare(0, prefix.size(), prefix) == 0;
}

void printUsage(const char* program) {
    std::cerr
        << "Usage: " << program
        << " [--host=127.0.0.1] [--port=8080] [--clients=10] "
        << "[--requests=10000] [--mode=set|get|mixed]\n";
}

BenchmarkConfig parseConfig(int argc, char* argv[]) {
    BenchmarkConfig config;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];

        if (startsWith(arg, "--host=")) {
            config.host = arg.substr(7);
            continue;
        }

        if (startsWith(arg, "--port=")) {
            config.port = std::stoi(arg.substr(7));
            continue;
        }

        if (startsWith(arg, "--clients=")) {
            config.clients = std::stoi(arg.substr(10));
            continue;
        }

        if (startsWith(arg, "--requests=")) {
            config.requests = std::stoi(arg.substr(11));
            continue;
        }

        if (startsWith(arg, "--mode=")) {
            const std::string mode = arg.substr(7);
            if (mode == "set") {
                config.mode = BenchmarkMode::SET;
            } else if (mode == "get") {
                config.mode = BenchmarkMode::GET;
            } else if (mode == "mixed") {
                config.mode = BenchmarkMode::MIXED;
            } else {
                printUsage(argv[0]);
                std::exit(1);
            }
            continue;
        }

        printUsage(argv[0]);
        std::exit(1);
    }

    if (config.clients <= 0 || config.requests <= 0) {
        std::cerr << "clients and requests must be positive\n";
        std::exit(1);
    }

    return config;
}

bool sendLine(int socketFd, const std::string& message) {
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

int connectToServer(const BenchmarkConfig& config) {
    const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0) {
        return -1;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(config.port));

    if (::inet_pton(AF_INET, config.host.c_str(), &address.sin_addr) <= 0) {
        ::close(socketFd);
        return -1;
    }

    if (::connect(socketFd,
                  reinterpret_cast<sockaddr*>(&address),
                  sizeof(address)) < 0) {
        ::close(socketFd);
        return -1;
    }

    return socketFd;
}

bool executeRequest(int socketFd,
                    const std::string& request,
                    std::string& response,
                    double& latencyMs) {
    const auto start = std::chrono::steady_clock::now();

    if (!sendLine(socketFd, request)) {
        return false;
    }

    if (!readLine(socketFd, response)) {
        return false;
    }

    const auto end = std::chrono::steady_clock::now();
    latencyMs = std::chrono::duration<double, std::milli>(end - start).count();
    return true;
}

bool seedKeys(const BenchmarkConfig& config, int keyCount) {
    const int socketFd = connectToServer(config);
    if (socketFd < 0) {
        return false;
    }

    for (int i = 0; i < keyCount; ++i) {
        std::ostringstream request;
        request << "SET bench_key_" << i << " seed_value_" << i;

        std::string response;
        double latencyMs = 0.0;
        if (!executeRequest(socketFd, request.str(), response, latencyMs) ||
            response != "OK") {
            ::close(socketFd);
            return false;
        }
    }

    ::close(socketFd);
    return true;
}

std::string buildRequest(BenchmarkMode mode,
                         int requestIndex,
                         std::mt19937& rng) {
    std::ostringstream request;

    switch (mode) {
        case BenchmarkMode::SET:
            request << "SET bench_key_" << (requestIndex % 1000)
                    << " value_" << requestIndex;
            break;
        case BenchmarkMode::GET:
            request << "GET bench_key_" << (requestIndex % 1000);
            break;
        case BenchmarkMode::MIXED: {
            std::uniform_int_distribution<int> dist(1, 100);
            if (dist(rng) <= 80) {
                request << "GET bench_key_" << (requestIndex % 1000);
            } else {
                request << "SET bench_key_" << (requestIndex % 1000)
                        << " value_" << requestIndex;
            }
            break;
        }
    }

    return request.str();
}

bool isSuccessfulResponse(const std::string& response) {
    return response == "OK" || response == "NOT_FOUND";
}

void worker(const BenchmarkConfig& config,
            int threadId,
            int requestsPerThread,
            GlobalStats& stats) {
    const int socketFd = connectToServer(config);
    if (socketFd < 0) {
        return;
    }

    std::mt19937 rng(static_cast<std::uint32_t>(threadId + 1));
    ThreadResult local;

    for (int i = 0; i < requestsPerThread; ++i) {
        const std::string request =
            buildRequest(config.mode, threadId * requestsPerThread + i, rng);

        std::string response;
        double latencyMs = 0.0;
        ++local.completed;

        if (!executeRequest(socketFd, request, response, latencyMs)) {
            continue;
        }

        if (isSuccessfulResponse(response)) {
            ++local.successful;
            local.latencies_ms.push_back(latencyMs);
        }
    }

    ::close(socketFd);

    std::lock_guard<std::mutex> lock(stats.mutex);
    stats.completed += local.completed;
    stats.successful += local.successful;
    stats.latencies_ms.insert(stats.latencies_ms.end(),
                              local.latencies_ms.begin(),
                              local.latencies_ms.end());
}

const char* modeName(BenchmarkMode mode) {
    switch (mode) {
        case BenchmarkMode::SET:
            return "set";
        case BenchmarkMode::GET:
            return "get";
        case BenchmarkMode::MIXED:
            return "mixed";
    }
    return "unknown";
}

}  // namespace

int main(int argc, char* argv[]) {
    const BenchmarkConfig config = parseConfig(argc, argv);

    if (config.mode == BenchmarkMode::GET ||
        config.mode == BenchmarkMode::MIXED) {
        const int seedCount = 1000;
        if (!seedKeys(config, seedCount)) {
            std::cerr << "Failed to seed benchmark keys\n";
            return 1;
        }
    }

    const int baseRequests = config.requests / config.clients;
    const int remainder = config.requests % config.clients;

    GlobalStats stats;
    const auto benchmarkStart = std::chrono::steady_clock::now();

    std::vector<std::thread> threads;
    threads.reserve(static_cast<std::size_t>(config.clients));

    for (int client = 0; client < config.clients; ++client) {
        const int requestsForThread = baseRequests + (client < remainder ? 1 : 0);
        threads.emplace_back(worker,
                             config,
                             client,
                             requestsForThread,
                             std::ref(stats));
    }

    for (std::thread& thread : threads) {
        thread.join();
    }

    const auto benchmarkEnd = std::chrono::steady_clock::now();
    const double durationSeconds =
        std::chrono::duration<double>(benchmarkEnd - benchmarkStart).count();

    double minLatencyMs = std::numeric_limits<double>::max();
    double maxLatencyMs = 0.0;
    double totalLatencyMs = 0.0;

    for (double latency : stats.latencies_ms) {
        minLatencyMs = std::min(minLatencyMs, latency);
        maxLatencyMs = std::max(maxLatencyMs, latency);
        totalLatencyMs += latency;
    }

    if (stats.latencies_ms.empty()) {
        minLatencyMs = 0.0;
    }

    const double averageLatencyMs =
        stats.latencies_ms.empty()
            ? 0.0
            : totalLatencyMs /
                  static_cast<double>(stats.latencies_ms.size());

    const double throughput =
        durationSeconds > 0.0
            ? static_cast<double>(stats.successful) / durationSeconds
            : 0.0;

    const double successRate =
        stats.completed == 0
            ? 0.0
            : (static_cast<double>(stats.successful) /
               static_cast<double>(stats.completed)) *
                  100.0;

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Benchmark Results\n\n";
    std::cout << "Mode: " << modeName(config.mode) << '\n';
    std::cout << "Clients: " << config.clients << '\n';
    std::cout << "Requests: " << config.requests << '\n';
    std::cout << "Duration: " << durationSeconds << " seconds\n";
    std::cout << "Throughput: " << throughput << " req/sec\n";
    std::cout << "Average Latency: " << averageLatencyMs << " ms\n";
    std::cout << "Min Latency: " << minLatencyMs << " ms\n";
    std::cout << "Max Latency: " << maxLatencyMs << " ms\n";
    std::cout << "Success Rate: " << successRate << " %\n";

    return stats.successful == 0 ? 1 : 0;
}
