cmake_minimum_required(VERSION 3.15)
project(QuickSymlink LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(QuickSymlink WIN32 main.cpp)

target_link_libraries(QuickSymlink PRIVATE
    shell32
    ole32
    shlwapi
    advapi32
    uuid
)
