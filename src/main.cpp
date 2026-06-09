#include "common/NodeConfig.h"
#include "server/Server.h"

int main(int argc, char* argv[]) {
    const kv::ServerConfig config = kv::parseServerConfig(argc, argv);
    kv::Server server(config);
    server.run();
    return 0;
}
