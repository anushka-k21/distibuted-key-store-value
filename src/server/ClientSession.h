#pragma once

#include "common/SocketHandle.h"
#include "protocol/CommandParser.h"
#include "storage/StorageEngine.h"

#include <string>

namespace kv {

// Handles protocol processing for a single connected client.
class ClientSession {
public:
    ClientSession(int clientFd, StorageEngine& storage);

    void run();

private:
    std::string executeCommand(const std::string& rawLine);

    SocketHandle socket_;
    StorageEngine& storage_;
    CommandParser parser_;
};

}  // namespace kv
