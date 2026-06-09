#pragma once

#include <string>

namespace kv {

enum class LogLevel {
    INFO,
    WARN,
    ERROR
};

class Logger {
public:
    static void info(const std::string& message);
    static void warn(const std::string& message);
    static void error(const std::string& message);

private:
    static void log(LogLevel level, const std::string& message);
};

}  // namespace kv
