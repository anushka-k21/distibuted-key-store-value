#pragma once

namespace kv {

class FollowerConnection;
class StorageEngine;

// Exports leader state and coordinates full snapshot transfer to followers.
class SyncManager {
public:
    explicit SyncManager(StorageEngine& storage);

    bool sendSnapshot(FollowerConnection& connection);

private:
    StorageEngine& storage_;
};

}  // namespace kv
