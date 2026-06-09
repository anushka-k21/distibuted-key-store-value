#pragma once

#include <string>

namespace kv {

enum class CommandType {
    SET,
    GET,
    DEL,
    SAVE,
    INFO,
    EXIT,
    INVALID
};

struct Command {
    CommandType type = CommandType::INVALID;
    std::string key;
    std::string value;
};

}  // namespace kv
