cmake_minimum_required(VERSION 3.14)
project(distributed-kv-store VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(kv-server
    src/main.cpp
    src/common/NodeConfig.cpp
    src/common/SocketIO.cpp
    src/observability/Logger.cpp
    src/observability/MetricsCollector.cpp
    src/server/Server.cpp
    src/server/ClientSession.cpp
    src/server/ReplicationSession.cpp
    src/concurrency/TaskQueue.cpp
    src/concurrency/ThreadPool.cpp
    src/protocol/CommandParser.cpp
    src/storage/KVStore.cpp
    src/storage/SnapshotManager.cpp
    src/storage/WALManager.cpp
    src/storage/StorageEngine.cpp
    src/replication/FollowerConnection.cpp
    src/replication/SyncManager.cpp
    src/replication/ReplicationManager.cpp
)

target_include_directories(kv-server PRIVATE src)

add_executable(benchmark-client
    tools/benchmark_client.cpp
)

find_package(Threads REQUIRED)
target_link_libraries(kv-server PRIVATE Threads::Threads)
target_link_libraries(benchmark-client PRIVATE Threads::Threads)
