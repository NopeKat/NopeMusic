add_executable(nope_music_state_machine_test state_machine_test.cpp)
target_link_libraries(nope_music_state_machine_test PRIVATE nope_music_core)
target_include_directories(nope_music_state_machine_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)

add_executable(nope_music_abi_test abi_test.cpp)
target_link_libraries(nope_music_abi_test PRIVATE nope_music_core)
target_compile_definitions(nope_music_abi_test
  PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")

add_test(NAME state_machine COMMAND nope_music_state_machine_test)
add_test(NAME abi COMMAND nope_music_abi_test)

add_executable(nope_music_sha256_test sha256_test.cpp)
target_link_libraries(nope_music_sha256_test PRIVATE nope_music_core)
target_include_directories(nope_music_sha256_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME sha256 COMMAND nope_music_sha256_test)

add_executable(nope_music_sample_convert_test sample_convert_test.cpp)
target_link_libraries(nope_music_sample_convert_test PRIVATE nope_music_core)
target_include_directories(nope_music_sample_convert_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME sample_convert COMMAND nope_music_sample_convert_test)

add_executable(nope_music_ring_buffer_test ring_buffer_test.cpp)
target_link_libraries(nope_music_ring_buffer_test PRIVATE nope_music_core)
target_include_directories(nope_music_ring_buffer_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME ring_buffer COMMAND nope_music_ring_buffer_test)

add_executable(nope_music_output_test output_test.cpp)
target_link_libraries(nope_music_output_test PRIVATE nope_music_core)
target_include_directories(nope_music_output_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME output COMMAND nope_music_output_test)

add_executable(nope_music_path_key_test path_key_test.cpp)
target_link_libraries(nope_music_path_key_test PRIVATE nope_music_core)
target_include_directories(nope_music_path_key_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
add_test(NAME path_key COMMAND nope_music_path_key_test)

add_executable(nope_music_library_test library_test.cpp)
target_link_libraries(nope_music_library_test PRIVATE nope_music_core)
target_include_directories(nope_music_library_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
target_compile_definitions(nope_music_library_test
  PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
add_test(NAME library COMMAND nope_music_library_test)

if(NOPE_MUSIC_WITH_FFMPEG)
  add_executable(nope_music_decoder_test decoder_test.cpp)
  target_link_libraries(nope_music_decoder_test PRIVATE nope_music_core)
  target_include_directories(nope_music_decoder_test
    PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
  target_compile_definitions(nope_music_decoder_test
    PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
  add_test(NAME decoder COMMAND nope_music_decoder_test)

  add_executable(nope_music_engine_test player_engine_test.cpp)
  target_link_libraries(nope_music_engine_test PRIVATE nope_music_core)
  target_include_directories(nope_music_engine_test
    PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
  target_compile_definitions(nope_music_engine_test
    PRIVATE "NOPE_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/build/fixtures\"")
  add_test(NAME engine COMMAND nope_music_engine_test)

  if(WIN32 AND FFmpeg_BIN_DIR)
    file(GLOB _test_ffmpeg_dlls "${FFmpeg_BIN_DIR}/*.dll")
    foreach(_test nope_music_decoder_test nope_music_engine_test)
      foreach(_dll IN LISTS _test_ffmpeg_dlls)
        add_custom_command(TARGET ${_test} POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E copy_if_different
                  "${_dll}" "$<TARGET_FILE_DIR:${_test}>")
      endforeach()
    endforeach()
  endif()
endif()
