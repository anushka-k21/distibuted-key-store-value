#pragma once

#include <cstddef>

namespace kv {

constexpr const char* HOST = "127.0.0.1";
constexpr int PORT = 8080;
constexpr int BACKLOG = 128;
constexpr std::size_t BUFFER_SIZE = 4096;
constexpr std::size_t DEFAULT_WORKER_COUNT = 4;

constexpr const char* SNAPSHOT_PATH = "snapshot.db";
constexpr const char* WAL_PATH = "wal.log";

}  // namespace kv
