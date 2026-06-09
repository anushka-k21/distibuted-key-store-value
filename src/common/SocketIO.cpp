#include "common/SocketIO.h"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <sys/socket.h>

namespace kv {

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

}  // namespace kv
