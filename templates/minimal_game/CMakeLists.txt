cmake_minimum_required(VERSION 3.28)
project(UmbraMinimalGame LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Umbra25D REQUIRED)

add_executable(minimal_game main.cpp)
target_link_libraries(minimal_game PRIVATE umbra::engine)
