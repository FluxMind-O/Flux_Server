#include "server.h"

#include <arpa/inet.h>
#include <mysql/mysql.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <sstream>
#include <vector>

namespace {
//按空格拆分简单文本命令
std::vector<std::string> split_words(const std::string& line) {
    std::vector<std::string> words;
    std::istringstream iss(line);
    std::string word;
    while (iss >> word) {
        words.push_back(word);
    }
    return words;
}

//对用户输入做转义，避免引号等特殊字符把SQL拼坏
std::string mysql_escape(MYSQL* conn, const std::string& input) {
    std::string output;
    output.resize(input.size() * 2 + 1);
    unsigned long real_len = mysql_real_escape_string(
        conn, &output[0], input.c_str(), static_cast<unsigned long>(input.size()));
    output.resize(real_len);
    return output;
}
}  // namespace

epoll_server::epoll_server(int port, int thread_num, const DB_config& db_config)
    : port_(port),
      listen_fd(-1),
      epoll_fd(-1),
      thread_pool_(thread_num > 0 ? static_cast<size_t>(thread_num) : 4),
      db_config_(db_config) {
    if (!init_sql_pool()) {
        throw std::runtime_error("MySQL pool init failed");
    }
    if (!init_listen()) {
        throw std::runtime_error("Listen socket init failed");
    }
}

bool epoll_server::init_sql_pool() {
    bool ok = SqlConnPool::get_instance()->init(db_config_.host.c_str(), db_config_.port,
                                                db_config_.user.c_str(), db_config_.passwd.c_str(),
                                                db_config_.db_name.c_str(), db_config_.conn_size);
    if (!ok) {
        std::cerr << "[MySQL] init failed, host=" << db_config_.host
                  << " db=" << db_config_.db_name << std::endl;
        return false;
    }

    std::cout << "[MySQL] pool ready, free_conn="
              << SqlConnPool::get_instance()->get_free_conn() << std::endl;
    return true;
}

bool epoll_server::init_listen() {
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);  //创建监听socket
    if (listen_fd == -1) {
        perror("socket");
        return false;
    }

    int reuse = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    //绑定地址的bind(),监听listen()
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(listen_fd, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
        perror("bind");
        return false;
    }

    if (listen(listen_fd, SOMAXCONN) == -1) {
        perror("listen");
        return false;
    }

    if (set_nonblocking(listen_fd) == -1) {
        perror("set_nonblocking");
        return false;
    }

    //1.创建epoll实例
    epoll_fd = epoll_create1(0);
    if (epoll_fd == -1) {
        perror("epoll_create1");
        return false;
    }

    //2.把监听fd加入epoll(LT)
    if (!add_fd(epoll_fd, listen_fd, EPOLLIN)) {
        perror("epoll_ctl add listen_fd");
        return false;
    }

    std::cout << "[Server] start on port " << port_ << std::endl;
    return true;
}

std::shared_ptr<client_data> epoll_server::get_client(int fd) {
    std::lock_guard<std::mutex> lock(client_mutex);
    auto it = client_s.find(fd);
    if (it == client_s.end()) {
        return nullptr;
    }
    return it->second;
}

bool epoll_server::pop_one_request(const std::shared_ptr<client_data>& client,
                                   std::string& request) {
    std::lock_guard<std::mutex> lock(client->buf_mutex);
    if (client->is_closed || client->is_processing) {
        return false;
    }

    size_t pos = client->read_buf.find('\n');
    if (pos == std::string::npos) {
        return false;
    }

    request = trim_line(client->read_buf.substr(0, pos));  //按一行一个命令切包
    client->read_buf.erase(0, pos + 1);
    client->is_processing = true;
    return true;
}

void epoll_server::submit_request(const std::shared_ptr<client_data>& client,
                                  const std::string& request) {
    //Reactor: 主线程只负责收发IO，业务逻辑交给线程池
    thread_pool_.enqueue([this, client, request] { process_request(client, request); });
}

std::string epoll_server::register_user(const std::string& user, const std::string& passwd) {
    MYSQL* sql = nullptr;
    SqlConnRAII sql_raii(&sql, SqlConnPool::get_instance());
    if (sql == nullptr) {
        return "ERR mysql connection unavailable\n";
    }

    std::string esc_user = mysql_escape(sql, user);
    std::string esc_pass = mysql_escape(sql, passwd);
    std::string insert_sql = "INSERT INTO users(username, passwd) VALUES('" + esc_user +
                             "', '" + esc_pass + "')";

    if (mysql_query(sql, insert_sql.c_str()) != 0) {
        if (mysql_errno(sql) == 1062) {
            return "ERR user exists\n";
        }
        return std::string("ERR mysql insert failed: ") + mysql_error(sql) + "\n";
    }
    return "OK register\n";
}

std::string epoll_server::login_user(const std::string& user, const std::string& passwd) {
    MYSQL* sql = nullptr;
    SqlConnRAII sql_raii(&sql, SqlConnPool::get_instance());
    if (sql == nullptr) {
        return "ERR mysql connection unavailable\n";
    }

    std::string esc_user = mysql_escape(sql, user);
    std::string query_sql =
        "SELECT passwd FROM users WHERE username='" + esc_user + "' LIMIT 1";

    if (mysql_query(sql, query_sql.c_str()) != 0) {
        return std::string("ERR mysql query failed: ") + mysql_error(sql) + "\n";
    }

    MYSQL_RES* result = mysql_store_result(sql);
    if (result == nullptr) {
        return std::string("ERR mysql store result failed: ") + mysql_error(sql) + "\n";
    }

    MYSQL_ROW row = mysql_fetch_row(result);
    if (row == nullptr) {
        mysql_free_result(result);
        return "ERR user not found\n";
    }

    std::string db_passwd = row[0] == nullptr ? "" : row[0];
    mysql_free_result(result);

    if (db_passwd != passwd) {
        return "ERR password error\n";
    }
    return "OK login\n";
}

std::string epoll_server::handle_command(const std::string& request, bool& close_after_write) {
    close_after_write = false;
    if (request.empty()) {
        return "ERR empty request\n";
    }

    std::vector<std::string> args = split_words(request);
    if (args.empty()) {
        return "ERR bad request\n";
    }

    if (args[0] == "PING") {  //探活命令
        return "PONG\n";
    }
    if (args[0] == "QUIT") {  //客户端主动退出
        close_after_write = true;
        return "BYE\n";
    }
    if (args[0] == "REGISTER") {
        if (args.size() != 3) {
            return "ERR usage: REGISTER username password\n";
        }
        return register_user(args[1], args[2]);
    }
    if (args[0] == "LOGIN") {
        if (args.size() != 3) {
            return "ERR usage: LOGIN username password\n";
        }
        return login_user(args[1], args[2]);
    }
    if (args[0] == "HELP") {
        return "OK command: PING | REGISTER user pass | LOGIN user pass | QUIT\n";
    }
    return "ERR unsupported command\n";
}

void epoll_server::process_request(const std::shared_ptr<client_data>& client,
                                   const std::string& request) {
    bool close_after_write = false;
    std::string response = handle_command(request, close_after_write);
    std::string next_request;
    bool need_submit = false;
    bool closed = false;
    int fd = client->fd;

    {
        std::lock_guard<std::mutex> lock(client->buf_mutex);
        if (client->is_closed) {
            client->is_processing = false;
            return;
        }

        client->write_buf += response;  //业务线程先把响应放进写缓冲区
        client->close_after_write = client->close_after_write || close_after_write;
        client->is_processing = false;

        size_t pos = client->read_buf.find('\n');
        if (pos != std::string::npos) {
            next_request = trim_line(client->read_buf.substr(0, pos));
            client->read_buf.erase(0, pos + 1);
            client->is_processing = true;
            need_submit = true;
        }
        closed = client->is_closed;
    }

    if (!closed) {
        mod_fd(epoll_fd, fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP);  //通知主线程后面可写回客户端
    }
    if (need_submit) {
        submit_request(client, next_request);
    }
}

void epoll_server::handle_accept() {
    while (true) {
        struct sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);
        int conn_fd = accept(listen_fd, (struct sockaddr*)&client_addr, &len);
        if (conn_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;  //LT模式下把这一轮新连接收完
            }
            perror("accept");
            break;
        }

        if (set_nonblocking(conn_fd) == -1) {
            close(conn_fd);
            continue;
        }

        if (!add_fd(epoll_fd, conn_fd, EPOLLIN | EPOLLRDHUP)) {  //客户端socket也是LT监听
            close(conn_fd);
            continue;
        }

        char ip[INET_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET, &client_addr.sin_addr, ip, sizeof(ip));

        std::shared_ptr<client_data> client(new client_data());
        client->fd = conn_fd;
        client->client_addr = client_addr;
        client->client_ip = std::string(ip) + ":" + std::to_string(ntohs(client_addr.sin_port));

        {
            std::lock_guard<std::mutex> lock(client_mutex);
            client_s[conn_fd] = client;
        }

        std::cout << "[Connect] " << client->client_ip << " (fd=" << conn_fd << ")"
                  << std::endl;
    }
}

void epoll_server::handle_read(int fd) {
    std::shared_ptr<client_data> client = get_client(fd);
    if (client == nullptr) {
        return;
    }

    char buf[Buf_size];
    while (true) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            std::lock_guard<std::mutex> lock(client->buf_mutex);
            client->read_buf.append(buf, n);  //先把数据攒到读缓冲区
            continue;
        }
        if (n == 0) {
            close_client(fd, "Client closed");
            return;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            break;  //当前已经读干净了
        }
        close_client(fd, "Read error");
        return;
    }

    std::string request;
    if (pop_one_request(client, request)) {
        submit_request(client, request);
    }
}

void epoll_server::handle_write(int fd) {
    std::shared_ptr<client_data> client = get_client(fd);
    if (client == nullptr) {
        return;
    }

    while (true) {
        std::string current_buf;
        bool client_closed = false;
        bool should_close = false;

        {
            std::lock_guard<std::mutex> lock(client->buf_mutex);
            current_buf = client->write_buf;
            client_closed = client->is_closed;
            should_close = client->close_after_write;
        }

        if (client_closed) {
            return;
        }
        if (current_buf.empty()) {
            if (should_close) {
                close_client(fd, "Client quit");
                return;
            }
            mod_fd(epoll_fd, fd, EPOLLIN | EPOLLRDHUP);
            return;
        }

        ssize_t n = send(fd, current_buf.data(), current_buf.size(), MSG_NOSIGNAL);
        if (n > 0) {
            std::lock_guard<std::mutex> lock(client->buf_mutex);
            client->write_buf.erase(0, static_cast<size_t>(n));  //把已经发出去的部分删掉
            continue;
        }
        if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            mod_fd(epoll_fd, fd, EPOLLIN | EPOLLOUT | EPOLLRDHUP);
            return;
        }
        close_client(fd, "Write error");
        return;
    }
}

void epoll_server::close_client(int fd, const char* reason) {
    std::shared_ptr<client_data> client;
    {
        std::lock_guard<std::mutex> lock(client_mutex);
        auto it = client_s.find(fd);
        if (it == client_s.end()) {
            return;
        }
        client = it->second;
        client_s.erase(it);
    }

    {
        std::lock_guard<std::mutex> lock(client->buf_mutex);
        if (client->is_closed) {
            return;
        }
        client->is_closed = true;
    }

    std::cout << "[Disconnect] fd=" << fd << " (" << client->client_ip
              << ") Reason: " << reason << std::endl;
    remove_fd(epoll_fd, fd);
    close(fd);
}

void epoll_server::run() {
    while (true) {
        int nfds = epoll_wait(epoll_fd, events_, Max_events, -1);  //等待就绪事件
        if (nfds == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nfds; i++) {
            int fd = events_[i].data.fd;
            uint32_t ev = events_[i].events;

            if (fd == listen_fd) {  //新连接到来
                handle_accept();
                continue;
            }
            if (ev & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) {
                close_client(fd, "Error/Hangup");
                continue;
            }
            if (ev & EPOLLIN) {  //可读事件(客户端在发命令)
                handle_read(fd);
            }
            if (ev & EPOLLOUT) {  //可写事件(服务器给客户端回响应)
                handle_write(fd);
            }
        }
    }
}

epoll_server::~epoll_server() {
    {
        std::lock_guard<std::mutex> lock(client_mutex);
        for (std::unordered_map<int, std::shared_ptr<client_data>>::iterator it = client_s.begin();
             it != client_s.end(); ++it) {
            close(it->first);
        }
        client_s.clear();
    }

    if (epoll_fd != -1) {
        close(epoll_fd);
    }
    if (listen_fd != -1) {
        close(listen_fd);
    }

    SqlConnPool::get_instance()->close_pool();
}
