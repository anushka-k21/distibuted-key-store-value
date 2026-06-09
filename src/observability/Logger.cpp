#include "observability/Logger.h"

#include <iostream>
#include <mutex>

namespace kv {

namespace {

std::mutex g_logMutex;

const char* levelName(LogLevel level) {
    switch (level) {
        case LogLevel::INFO:
            return "INFO";
        case LogLevel::WARN:
            return "WARN";
        case LogLevel::ERROR:
            return "ERROR";
    }
    return "UNKNOWN";
}

}  // namespace

void Logger::log(LogLevel level, const std::string& message) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    std::cerr << '[' << levelName(level) << "] " << message << '\n';
}

void Logger::info(const std::string& message) {
    log(LogLevel::INFO, message);
}

void Logger::warn(const std::string& message) {
    log(LogLevel::WARN, message);
}

void Logger::error(const std::string& message) {
    log(LogLevel::ERROR, message);
}

}  // namespace kv
