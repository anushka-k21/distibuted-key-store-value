#pragma once

#include "protocol/Command.h"

#include <string>

namespace kv {

class CommandParser {
public:
    Command parse(const std::string& raw) const;
};

}  // namespace kv
