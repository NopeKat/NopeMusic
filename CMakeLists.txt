cmake_minimum_required(VERSION 4.4.4)
project(NopeMusic VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NOPE_MUSIC_BUILD_TESTS "Build core unit tests" ON)

add_subdirectory(src/core)

if(NOPE_MUSIC_BUILD_TESTS)
  enable_testing()
  add_subdirectory(src/core/tests)
endif()
