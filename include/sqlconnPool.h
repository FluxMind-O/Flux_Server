#ifndef SQL_CONN_POOL_H
#define SQL_CONN_POOL_H

#include <mysql/mysql.h>

#include <condition_variable>
#include <mutex>
#include <queue>

class SqlConnPool {
   private:
    SqlConnPool();
    ~SqlConnPool();
    SqlConnPool(const SqlConnPool&) = delete;
    SqlConnPool& operator=(const SqlConnPool&) = delete;

    bool prepare_database(const char* host, int port, const char* user, const char* passwd,
                          const char* db_name);

    int MAX_CONN;
    int CUR_CONN;
    int FREE_CONN;
    std::queue<MYSQL*> conn_que;
    std::mutex queue_mutex;
    std::condition_variable condition;

   public:
    static SqlConnPool* get_instance();

    bool init(const char* host, int port, const char* user, const char* passwd,
              const char* db_name, int conn_size);
    MYSQL* get_connection();
    void free_connection(MYSQL* conn);
    void close_pool();
    int get_free_conn();
};

class SqlConnRAII {
   private:
    MYSQL* conn_;
    SqlConnPool* pool_;

   public:
    SqlConnRAII(MYSQL** sql, SqlConnPool* pool);
    ~SqlConnRAII();
};

#endif
