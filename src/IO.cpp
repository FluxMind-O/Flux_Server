#include "IO.h"

#include <cstring>

//设置非阻塞IO
int set_nonblocking(int fd) {
    int old_option = fcntl(fd, F_GETFL);
    if (old_option == -1) {
        return -1;
    }
    int new_option = old_option | O_NONBLOCK;
    if (fcntl(fd, F_SETFL, new_option) == -1) {
        return -1;
    }
    return old_option;
}

//把fd加入epoll监听
bool add_fd(int epoll_fd, int fd, uint32_t events) {
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.data.fd = fd;
    ev.events = events;
    return epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev) != -1;
}

//修改fd关注的事件
bool mod_fd(int epoll_fd, int fd, uint32_t events) {
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.data.fd = fd;
    ev.events = events;
    return epoll_ctl(epoll_fd, EPOLL_CTL_MOD, fd, &ev) != -1;
}

//把fd从epoll里移除
void remove_fd(int epoll_fd, int fd) {
    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
}

//去掉协议行前后的空白字符，避免多一个\r或者空格影响命令解析
std::string trim_line(const std::string& line) {
    size_t begin = 0;
    size_t end = line.size();

    while (begin < end && (line[begin] == ' ' || line[begin] == '\t' || line[begin] == '\r' || line[begin] == '\n')) {
        ++begin;
    }
    while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r' || line[end - 1] == '\n')) {
        --end;
    }
    return line.substr(begin, end - begin);
}
