# Shared headers target (cross-directory, no business logic).
add_library(nope_music_shared INTERFACE)
target_include_directories(nope_music_shared
  INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../shared/include>
    $<INSTALL_INTERFACE:include>
)

set(NOPE_MUSIC_CORE_SOURCES
  src/abi/player.cpp
  src/abi/status.cpp
  src/playback/playback_state.cpp
)

add_library(nope_music_core STATIC ${NOPE_MUSIC_CORE_SOURCES})

target_include_directories(nope_music_core
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    src
)

target_link_libraries(nope_music_core PUBLIC nope_music_shared)

# Shared library exposing the C ABI for native shells (P/Invoke, JNI, etc.).
add_library(nope_music SHARED ${NOPE_MUSIC_CORE_SOURCES})
target_include_directories(nope_music
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    src
)
target_link_libraries(nope_music PUBLIC nope_music_shared)
set_target_properties(nope_music PROPERTIES
  WINDOWS_EXPORT_ALL_SYMBOLS ON
  OUTPUT_NAME nope_music
)

add_executable(nope_probe probe/main.cpp)
target_link_libraries(nope_probe PRIVATE nope_music_core)
