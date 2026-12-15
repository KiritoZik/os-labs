cmake_minimum_required(VERSION 3.16)
project(coursework C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_definitions(_POSIX_C_SOURCE=200809L)
add_compile_options(-Wall -Wextra -Wpedantic)
include_directories(include)

add_executable(server src/server.c src/ipc.c src/history.c)
add_executable(client src/client.c src/ipc.c)
