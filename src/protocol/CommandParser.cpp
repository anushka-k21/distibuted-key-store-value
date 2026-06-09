#include "protocol/CommandParser.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace kv {

namespace {

std::string trim(const std::string& input) {
    const auto start = std::find_if_not(
        input.begin(), input.end(),
        [](unsigned char ch) { return std::isspace(ch); });

    const auto end = std::find_if_not(
        input.rbegin(), input.rend(),
        [](unsigned char ch) { return std::isspace(ch); }).base();

    if (start >= end) {
        return "";
    }
    return std::string(start, end);
}

std::string toUpper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return value;
}

}  // namespace

Command CommandParser::parse(const std::string& raw) const {
    const std::string line = trim(raw);
    if (line.empty()) {
        return Command{CommandType::INVALID};
    }

    std::istringstream stream(line);
    std::string verb;
    stream >> verb;
    if (verb.empty()) {
        return Command{CommandType::INVALID};
    }

    const std::string command = toUpper(verb);

    if (command == "SET") {
        std::string key;
        stream >> key;
        if (key.empty()) {
            return Command{CommandType::INVALID};
        }

        std::string value;
        std::getline(stream, value);
        value = trim(value);
        if (value.empty()) {
            return Command{CommandType::INVALID};
        }

        return Command{CommandType::SET, key, value};
    }

    if (command == "GET" || command == "DEL") {
        std::string key;
        stream >> key;

        std::string extra;
        stream >> extra;
        if (key.empty() || !extra.empty()) {
            return Command{CommandType::INVALID};
        }

        return Command{
            command == "GET" ? CommandType::GET : CommandType::DEL,
            key,
            ""
        };
    }

    if (command == "EXIT" || command == "SAVE" || command == "INFO") {
        std::string extra;
        stream >> extra;
        if (!extra.empty()) {
            return Command{CommandType::INVALID};
        }
        if (command == "EXIT") {
            return Command{CommandType::EXIT};
        }
        if (command == "SAVE") {
            return Command{CommandType::SAVE};
        }
        return Command{CommandType::INFO};
    }

    return Command{CommandType::INVALID};
}

}  // namespace kv
