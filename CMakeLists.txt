cmake_minimum_required(VERSION 3.10)
project(Ultimate_t LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

execute_process(
    COMMAND mysql_config --cflags
    OUTPUT_VARIABLE MYSQL_CFLAGS
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE MYSQL_CFLAGS_STATUS
)
execute_process(
    COMMAND mysql_config --libs
    OUTPUT_VARIABLE MYSQL_LIBS
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE MYSQL_LIBS_STATUS
)

if(NOT MYSQL_CFLAGS_STATUS EQUAL 0 OR NOT MYSQL_LIBS_STATUS EQUAL 0)
    message(FATAL_ERROR "mysql_config not found, cannot build server")
endif()

separate_arguments(MYSQL_CFLAGS_LIST UNIX_COMMAND "${MYSQL_CFLAGS}")
separate_arguments(MYSQL_LIBS_LIST UNIX_COMMAND "${MYSQL_LIBS}")

add_executable(server
    src/main.cpp
    src/server.cpp
    src/io.cpp
    src/thread.cpp
    src/sqlconnPool.cpp
)

target_include_directories(server PRIVATE include)
target_compile_options(server PRIVATE -Wall -Wextra -O2 ${MYSQL_CFLAGS_LIST})
target_link_libraries(server PRIVATE Threads::Threads ${MYSQL_LIBS_LIST})
