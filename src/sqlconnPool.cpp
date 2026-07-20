#include "sqlconnPool.h"

#include <iostream>
#include <string>

SqlConnPool::SqlConnPool() : MAX_CONN(0), CUR_CONN(0), FREE_CONN(0) {}

SqlConnPool::~SqlConnPool() {
    close_pool();
}

SqlConnPool* SqlConnPool::get_instance() {
    static SqlConnPool conn_pool;
    return &conn_pool;
}

bool SqlConnPool::prepare_database(const char* host, int port, const char* user,
                                   const char* passwd, const char* db_name) {
    MYSQL* sql = mysql_init(nullptr);
    if (sql == nullptr) {
        return false;
    }

    mysql_options(sql, MYSQL_SET_CHARSET_NAME, "utf8mb4");
    if (mysql_real_connect(sql, host, user, passwd, nullptr, port, nullptr, 0) == nullptr) {
        std::cerr << "[MySQL] connect failed: " << mysql_error(sql) << std::endl;
        mysql_close(sql);
        return false;
    }

    std::string create_db = std::string("CREATE DATABASE IF NOT EXISTS `") + db_name +
                            "` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_general_ci";
    if (mysql_query(sql, create_db.c_str()) != 0) {
        std::cerr << "[MySQL] create database failed: " << mysql_error(sql) << std::endl;
        mysql_close(sql);
        return false;
    }

    if (mysql_select_db(sql, db_name) != 0) {
        std::cerr << "[MySQL] select database failed: " << mysql_error(sql) << std::endl;
        mysql_close(sql);
        return false;
    }

    const char* create_user_table =
        "CREATE TABLE IF NOT EXISTS users ("
        "id INT PRIMARY KEY AUTO_INCREMENT,"
        "username VARCHAR(64) NOT NULL UNIQUE,"
        "passwd VARCHAR(128) NOT NULL,"
        "create_time TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

    if (mysql_query(sql, create_user_table) != 0) {
        std::cerr << "[MySQL] create table failed: " << mysql_error(sql) << std::endl;
        mysql_close(sql);
        return false;
    }

    mysql_close(sql);
    return true;
}

bool SqlConnPool::init(const char* host, int port, const char* user, const char* passwd,
                       const char* db_name, int conn_size) {
    std::unique_lock<std::mutex> lock(queue_mutex);
    if (!conn_que.empty()) {
        return true;
    }
    if (conn_size <= 0) {
        return false;
    }
    if (!prepare_database(host, port, user, passwd, db_name)) {
        return false;
    }

    for (int i = 0; i < conn_size; i++) {
        MYSQL* sql = mysql_init(nullptr);
        if (sql == nullptr) {
            continue;
        }

        mysql_options(sql, MYSQL_SET_CHARSET_NAME, "utf8mb4");
        if (mysql_real_connect(sql, host, user, passwd, db_name, port, nullptr, 0) == nullptr) {
            std::cerr << "[MySQL] pool connect failed: " << mysql_error(sql) << std::endl;
            mysql_close(sql);
            continue;
        }

        conn_que.push(sql);
    }

    MAX_CONN = static_cast<int>(conn_que.size());
    FREE_CONN = MAX_CONN;
    CUR_CONN = 0;
    return MAX_CONN > 0;
}

MYSQL* SqlConnPool::get_connection() {
    std::unique_lock<std::mutex> lock(queue_mutex);
    condition.wait(lock, [this] { return !conn_que.empty(); });

    MYSQL* sql = conn_que.front();
    conn_que.pop();
    --FREE_CONN;
    ++CUR_CONN;
    return sql;
}

void SqlConnPool::free_connection(MYSQL* conn) {
    if (conn == nullptr) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(queue_mutex);
        conn_que.push(conn);
        ++FREE_CONN;
        --CUR_CONN;
    }
    condition.notify_one();
}

void SqlConnPool::close_pool() {
    std::lock_guard<std::mutex> lock(queue_mutex);
    while (!conn_que.empty()) {
        MYSQL* sql = conn_que.front();
        conn_que.pop();
        mysql_close(sql);
    }
    MAX_CONN = 0;
    FREE_CONN = 0;
    CUR_CONN = 0;
}

int SqlConnPool::get_free_conn() {
    std::lock_guard<std::mutex> lock(queue_mutex);
    return FREE_CONN;
}

SqlConnRAII::SqlConnRAII(MYSQL** sql, SqlConnPool* pool) : conn_(nullptr), pool_(pool) {
    if (pool_ != nullptr) {
        conn_ = pool_->get_connection();
        if (sql != nullptr) {
            *sql = conn_;
        }
    }
}

SqlConnRAII::~SqlConnRAII() {
    if (pool_ != nullptr && conn_ != nullptr) {
        pool_->free_connection(conn_);
    }
}
