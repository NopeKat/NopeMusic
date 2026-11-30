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

if(NOPE_MUSIC_WITH_FFMPEG)
  list(APPEND NOPE_MUSIC_CORE_SOURCES src/audio/audio_decoder.cpp)
endif()

add_library(nope_music_core STATIC ${NOPE_MUSIC_CORE_SOURCES})

target_include_directories(nope_music_core
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    src
)

target_link_libraries(nope_music_core PUBLIC nope_music_shared)

if(NOPE_MUSIC_WITH_FFMPEG)
  target_compile_definitions(nope_music_core PRIVATE NOPE_MUSIC_WITH_FFMPEG)
  target_include_directories(nope_music_core PRIVATE ${FFmpeg_INCLUDE_DIR})
  target_link_libraries(nope_music_core PRIVATE ${FFmpeg_LIBRARIES})
endif()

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

if(NOPE_MUSIC_WITH_FFMPEG)
  target_compile_definitions(nope_music PRIVATE NOPE_MUSIC_WITH_FFMPEG)
  target_include_directories(nope_music PRIVATE ${FFmpeg_INCLUDE_DIR})
  target_link_libraries(nope_music PRIVATE ${FFmpeg_LIBRARIES})
endif()

set_target_properties(nope_music PROPERTIES
  WINDOWS_EXPORT_ALL_SYMBOLS ON
  OUTPUT_NAME nope_music
)

add_executable(nope_probe probe/main.cpp)
target_link_libraries(nope_probe PRIVATE nope_music_core)

if(NOPE_MUSIC_WITH_FFMPEG)
  target_compile_definitions(nope_probe PRIVATE NOPE_MUSIC_WITH_FFMPEG)
  target_include_directories(nope_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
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
