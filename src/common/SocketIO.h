#pragma once

#include <string>

namespace kv {

bool sendLine(int socketFd, const std::string& message);
bool readLine(int socketFd, std::string& line);

}  // namespace kv
