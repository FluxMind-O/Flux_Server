# Crux WebServer

## 描述：

这是一个用C++实现的一个高性能Web服务器。采用了 epoll LT+ 多线程Reactor模式,并且加入了我们自研的线程池和连接池。

## 文件目录：

```
Cruc_Webserver/
├── CMakeLists.txt
├── build/
├── include/
└── src/
    ├── io.cpp
    ├── main.cpp
    ├── server.cpp
    ├── sqlconnPool.cpp
    └── thread.cpp
```

## 技术详解：

## 功能介绍：

- 支持 HTTP 请求解析与处理
- 接入 MySQL 数据库，结合连接池优化访问性能
- 采用多线程高效处理并发客户端连接

## 依赖环境：

- CMake >= 3.10
- C++11 编译器（如 g++）
- MySQL Client 库（如 `libmysqlclient-dev` 或 `mysql-connector-c-devel`）

## 构建与运行：

```bash
mkdir build && cd build
cmake ..
make
./server
```

*(注：端口、数据库凭据等配置可按需修改)*
