#ifndef IO_H
#define IO_H

#include <sys/epoll.h>
#include <fcntl.h>
#include <unistd.h>

#include <string>

const int Max_events = 1024;
const int Buf_size = 4096;

//设置非阻塞IO
int set_nonblocking(int fd);
//把fd加入epoll监听
bool add_fd(int epoll_fd, int fd, uint32_t events);
//修改fd关注的事件
bool mod_fd(int epoll_fd, int fd, uint32_t events);
//把fd从epoll里移除
void remove_fd(int epoll_fd, int fd);
//去掉协议行前后的空白字符
std::string trim_line(const std::string& line);

#endif
