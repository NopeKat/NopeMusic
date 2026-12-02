add_executable(nopemusic_state_machine_test state_machine_test.cpp)
target_link_libraries(nopemusic_state_machine_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_state_machine_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)

add_executable(nopemusic_abi_test abi_test.cpp)
target_link_libraries(nopemusic_abi_test PRIVATE nopemusic_core)
target_compile_definitions(nopemusic_abi_test
  PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")

add_test(NAME state_machine COMMAND nopemusic_state_machine_test)
add_test(NAME abi COMMAND nopemusic_abi_test)

add_executable(nopemusic_sha256_test sha256_test.cpp)
target_link_libraries(nopemusic_sha256_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_sha256_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME sha256 COMMAND nopemusic_sha256_test)

add_executable(nopemusic_sample_convert_test sample_convert_test.cpp)
target_link_libraries(nopemusic_sample_convert_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_sample_convert_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME sample_convert COMMAND nopemusic_sample_convert_test)

add_executable(nopemusic_equalizer_test equalizer_test.cpp)
target_link_libraries(nopemusic_equalizer_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_equalizer_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME equalizer COMMAND nopemusic_equalizer_test)

add_executable(nopemusic_ring_buffer_test ring_buffer_test.cpp)
target_link_libraries(nopemusic_ring_buffer_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_ring_buffer_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME ring_buffer COMMAND nopemusic_ring_buffer_test)

add_executable(nopemusic_output_test output_test.cpp)
target_link_libraries(nopemusic_output_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_output_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME output COMMAND nopemusic_output_test)

add_executable(nopemusic_path_key_test path_key_test.cpp)
target_link_libraries(nopemusic_path_key_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_path_key_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME path_key COMMAND nopemusic_path_key_test)

add_executable(nopemusic_queue_controller_test queue_controller_test.cpp)
target_link_libraries(nopemusic_queue_controller_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_queue_controller_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME queue_controller COMMAND nopemusic_queue_controller_test)

add_executable(nopemusic_library_test library_test.cpp)
target_link_libraries(nopemusic_library_test PRIVATE nopemusic_core)
target_include_directories(nopemusic_library_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
target_compile_definitions(nopemusic_library_test
  PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
add_test(NAME library COMMAND nopemusic_library_test)

if(NOPEMUSIC_WITH_FFMPEG)
  add_executable(nopemusic_decoder_test decoder_test.cpp)
  target_link_libraries(nopemusic_decoder_test PRIVATE nopemusic_core)
  target_include_directories(nopemusic_decoder_test
    PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
  target_compile_definitions(nopemusic_decoder_test
    PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
  add_test(NAME decoder COMMAND nopemusic_decoder_test)

  add_executable(nopemusic_cover_cache_test cover_cache_test.cpp)
  target_link_libraries(nopemusic_cover_cache_test PRIVATE nopemusic_core)
  target_include_directories(nopemusic_cover_cache_test
    PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
  target_compile_definitions(nopemusic_cover_cache_test
    PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
  add_test(NAME cover_cache COMMAND nopemusic_cover_cache_test)

  add_executable(nopemusic_engine_test player_engine_test.cpp)
  target_link_libraries(nopemusic_engine_test PRIVATE nopemusic_core)
  target_include_directories(nopemusic_engine_test
    PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
  target_compile_definitions(nopemusic_engine_test
    PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
  add_test(NAME engine COMMAND nopemusic_engine_test)

  if(WIN32 AND FFmpeg_BIN_DIR)
    file(GLOB _test_ffmpeg_dlls "${FFmpeg_BIN_DIR}/*.dll")
    foreach(_test nopemusic_decoder_test nopemusic_cover_cache_test nopemusic_engine_test)
      foreach(_dll IN LISTS _test_ffmpeg_dlls)
        add_custom_command(TARGET ${_test} POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E copy_if_different
                  "${_dll}" "$<TARGET_FILE_DIR:${_test}>")
      endforeach()
    endforeach()
  endif()
endif()
