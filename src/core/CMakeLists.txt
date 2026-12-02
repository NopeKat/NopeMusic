# Shared headers target (cross-directory, no business logic).
add_library(nopemusic_shared INTERFACE)
target_include_directories(nopemusic_shared
  INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../shared/include>
    $<INSTALL_INTERFACE:include>
)

# Pinned SQLite amalgamation, fetched by tools/deps/fetch-deps.ps1. The
# version comes from the lock file so it has a single source of truth.
set(NOPEMUSIC_SQLITE_LOCK
  "${PROJECT_SOURCE_DIR}/tools/deps/sqlite.lock.json")
if(NOT EXISTS "${NOPEMUSIC_SQLITE_LOCK}")
  message(FATAL_ERROR
    "SQLite lock file not found at ${NOPEMUSIC_SQLITE_LOCK}.")
endif()
file(READ "${NOPEMUSIC_SQLITE_LOCK}" NOPEMUSIC_SQLITE_LOCK_JSON)
string(JSON NOPEMUSIC_SQLITE_ASSET GET "${NOPEMUSIC_SQLITE_LOCK_JSON}" asset)
string(REGEX REPLACE "\\.zip$" "" NOPEMUSIC_SQLITE_DIR_NAME
  "${NOPEMUSIC_SQLITE_ASSET}")
set(NOPEMUSIC_SQLITE_DIR
  "${PROJECT_SOURCE_DIR}/.deps/src/${NOPEMUSIC_SQLITE_DIR_NAME}")
if(NOT EXISTS "${NOPEMUSIC_SQLITE_DIR}/sqlite3.c")
  message(FATAL_ERROR
    "SQLite amalgamation not found at ${NOPEMUSIC_SQLITE_DIR}. "
    "Run tools/deps/fetch-deps.ps1 before configuring.")
endif()

add_library(nope_sqlite3 STATIC "${NOPEMUSIC_SQLITE_DIR}/sqlite3.c")
target_include_directories(nope_sqlite3 PUBLIC "${NOPEMUSIC_SQLITE_DIR}")
target_compile_definitions(nope_sqlite3
  PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_DQS=0
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
)
set_target_properties(nope_sqlite3 PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
)
if(MSVC)
  target_compile_options(nope_sqlite3 PRIVATE /W0)
endif()

set(NOPEMUSIC_CORE_SOURCES
  src/abi/player.cpp
  src/abi/status.cpp
  src/abi/library.cpp
  src/abi/metadata.cpp
  src/playback/playback_state.cpp
  src/playback/player_engine.cpp
 src/playback/queue_controller.cpp
  src/audio/ring_buffer.cpp
  src/audio/null_output.cpp
  src/audio/audio_devices.cpp
  src/util/sha256.cpp
  src/util/logging.cpp
  src/storage/database.cpp
  src/library/path_key.cpp
  src/library/schema.cpp
  src/library/library.cpp
)

if(WIN32)
  list(APPEND NOPEMUSIC_CORE_SOURCES src/audio/wasapi_output.cpp)
endif()

if(NOPEMUSIC_WITH_FFMPEG)
  list(APPEND NOPEMUSIC_CORE_SOURCES
    src/audio/audio_decoder.cpp
  src/audio/equalizer.cpp
    src/audio/resampler.cpp
    src/audio/media_probe.cpp
    src/library/cover_cache.cpp
  )
endif()

function(nopemusic_configure_core target)
  target_include_directories(${target}
    PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
      $<INSTALL_INTERFACE:include>
    PRIVATE
      src
  )
  target_link_libraries(${target}
    PUBLIC nopemusic_shared
    PRIVATE nope_sqlite3
  )
  if(WIN32)
    target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(${target} PRIVATE ole32 uuid avrt)
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8)
  endif()
  if(NOPEMUSIC_WITH_FFMPEG)
    target_compile_definitions(${target} PRIVATE NOPEMUSIC_WITH_FFMPEG)
    target_include_directories(${target} PRIVATE ${FFmpeg_INCLUDE_DIR})
    target_link_libraries(${target} PRIVATE ${FFmpeg_LIBRARIES})
  endif()
endfunction()

add_library(nopemusic_core STATIC ${NOPEMUSIC_CORE_SOURCES})
nopemusic_configure_core(nopemusic_core)

# Shared library exposing the C ABI for native shells (P/Invoke, JNI, etc.).
add_library(nope_music SHARED ${NOPEMUSIC_CORE_SOURCES})
nopemusic_configure_core(nope_music)
set_target_properties(nope_music PROPERTIES
  WINDOWS_EXPORT_ALL_SYMBOLS ON
  OUTPUT_NAME nope_music
)

add_executable(nope_probe probe/main.cpp)
target_include_directories(nope_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(nope_probe PRIVATE nopemusic_core)
if(MSVC)
  target_compile_options(nope_probe PRIVATE /utf-8)
endif()

if(NOPEMUSIC_WITH_FFMPEG)
  target_compile_definitions(nope_probe PRIVATE NOPEMUSIC_WITH_FFMPEG)
  target_link_libraries(nope_probe PRIVATE ${FFmpeg_LIBRARIES})

  # Stage FFmpeg runtime DLLs next to the executables so they run without PATH.
  if(WIN32 AND FFmpeg_BIN_DIR)
    file(GLOB _ffmpeg_dlls "${FFmpeg_BIN_DIR}/*.dll")
    foreach(_exe nope_probe)
      if(TARGET ${_exe})
        foreach(_dll IN LISTS _ffmpeg_dlls)
          add_custom_command(TARGET ${_exe} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${_dll}" "$<TARGET_FILE_DIR:${_exe}>")
        endforeach()
      endif()
    endforeach()
  endif()
endif()
