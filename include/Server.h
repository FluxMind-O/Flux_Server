#ifndef SERVER_H
#define SERVER_H

#include <netinet/in.h>

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "IO.h"
#include "SqlConnPool.h"
#include "Thread.h"

struct DB_config {
    std::string host;      //数据库地址
    int port;              //数据库端口
    std::string user;      //数据库用户名
    std::string passwd;    //数据库密码
    std::string db_name;   //数据库名
    int conn_size;         //连接池大小
};

struct client_data {
    int fd;
    sockaddr_in client_addr;
    std::string client_ip;      //记录客户端ip:port
    std::string read_buf;       //读缓冲区
    std::string write_buf;      //写缓冲区
    bool is_processing;         //当前是否已有业务任务在线程池里处理
    bool is_closed;             //连接是否已经关闭
    bool close_after_write;     //发送完最后一个响应后是否关闭连接
    std::mutex buf_mutex;

    client_data()
        : fd(-1),
          is_processing(false),
          is_closed(false),
          close_after_write(false) {}
};

class epoll_server {
   private:
    int port_;
    int listen_fd;
    int epoll_fd;
    struct epoll_event events_[Max_events];  //建立输出缓冲区（内核->用户态）
    std::unordered_map<int, std::shared_ptr<client_data>> client_s;  //存客户端信息，fd->client
    std::mutex client_mutex;
    ThreadPool thread_pool_;
    DB_config db_config_;

    bool init_listen();
    bool init_sql_pool();
    std::shared_ptr<client_data> get_client(int fd);
    bool pop_one_request(const std::shared_ptr<client_data>& client, std::string& request);
    void submit_request(const std::shared_ptr<client_data>& client, const std::string& request);
    void process_request(const std::shared_ptr<client_data>& client, const std::string& request);
    std::string handle_command(const std::string& request, bool& close_after_write);
    std::string register_user(const std::string& user, const std::string& passwd);
    std::string login_user(const std::string& user, const std::string& passwd);

    void handle_accept();
    void handle_read(int fd);
    void handle_write(int fd);
    void close_client(int fd, const char* reason);

   public:
    epoll_server(int port, int thread_num, const DB_config& db_config);
    void run();
    ~epoll_server();
};

#endif
