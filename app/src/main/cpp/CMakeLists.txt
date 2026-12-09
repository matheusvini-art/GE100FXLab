cmake_minimum_required(VERSION 3.22.1)
project(ge100fx LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(oboe REQUIRED CONFIG)

add_library(ge100fx SHARED audio_engine.cpp)
target_link_libraries(ge100fx PRIVATE oboe::oboe android log)
target_compile_options(ge100fx PRIVATE -O3 -Wall -Wextra -Werror=return-type)
