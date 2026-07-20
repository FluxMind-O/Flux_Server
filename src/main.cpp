#include "server.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {
std::string env_or_default(const char* key, const char* default_value) {
    const char* value = std::getenv(key);
    return value == nullptr ? default_value : value;
}

int env_int_or_default(const char* key, int default_value) {
    const char* value = std::getenv(key);
    return value == nullptr ? default_value : std::atoi(value);
}
}  // namespace

int main(int argc, char* argv[]) {
    int port = (argc > 1) ? std::atoi(argv[1]) : 8080;
    int thread_num = (argc > 2) ? std::atoi(argv[2]) : 4;

    DB_config db_config;
    db_config.host = env_or_default("DB_HOST", "127.0.0.1");
    db_config.port = env_int_or_default("DB_PORT", 3306);
    db_config.user = env_or_default("DB_USER", "root");
    db_config.passwd = env_or_default("DB_PASS", "root");
    db_config.db_name = env_or_default("DB_NAME", "ultimate_t");
    db_config.conn_size = env_int_or_default("DB_CONN_SIZE", 4);

    std::cout << "[Config] port=" << port << " thread_num=" << thread_num
              << " db_host=" << db_config.host << " db_name=" << db_config.db_name
              << std::endl;

    try {
        epoll_server server(port, thread_num, db_config);
        server.run();
    } catch (const std::exception& e) {
        std::cerr << "[Fatal] " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
