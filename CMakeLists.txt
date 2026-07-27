cmake_minimum_required(VERSION 3.16)
project(haql-memory VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(haql_memory INTERFACE)
target_include_directories(haql_memory INTERFACE include)

add_executable(benchmark_memory tools/benchmark_memory.cpp)
target_link_libraries(benchmark_memory PRIVATE haql_memory)

add_executable(haql-memory tools/haql_memory.cpp)
target_link_libraries(haql-memory PRIVATE haql_memory)