#pragma once

#include "common/SocketHandle.h"
#include "storage/StorageEngine.h"

namespace kv {

// Handles inbound replication traffic on follower nodes.
class ReplicationSession {
public:
    ReplicationSession(int socketFd, StorageEngine& storage);

    void run();

private:
    bool handleSnapshotSync();
    bool applyReplicationLine(const std::string& line);

    SocketHandle socket_;
    StorageEngine& storage_;
};

}  // namespace kv
