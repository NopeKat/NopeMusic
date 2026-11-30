cmake_minimum_required(VERSION 4.4.4)
project(NopeMusic VERSION 0.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NOPEMUSIC_BUILD_TESTS "Build core unit tests" ON)
option(NOPEMUSIC_WITH_FFMPEG "Link FFmpeg into the core for decoding" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

if(NOPEMUSIC_WITH_FFMPEG)
  find_package(FFmpeg REQUIRED)
endif()

add_subdirectory(src/core)

if(NOPEMUSIC_BUILD_TESTS)
  enable_testing()
  add_subdirectory(src/core/tests)
endif()
