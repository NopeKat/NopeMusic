add_executable(nope_music_state_machine_test state_machine_test.cpp)
target_link_libraries(nope_music_state_machine_test PRIVATE nope_music_core)
target_include_directories(nope_music_state_machine_test
  PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)

add_executable(nope_music_abi_test abi_test.cpp)
target_link_libraries(nope_music_abi_test PRIVATE nope_music_core)

add_test(NAME state_machine COMMAND nope_music_state_machine_test)
add_test(NAME abi COMMAND nope_music_abi_test)

if(NOPE_MUSIC_WITH_FFMPEG)
  add_executable(nope_music_decoder_test decoder_test.cpp)
  target_link_libraries(nope_music_decoder_test PRIVATE nope_music_core)
  target_include_directories(nope_music_decoder_test
    PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
  add_test(NAME decoder COMMAND nope_music_decoder_test)

  if(WIN32 AND FFmpeg_BIN_DIR)
    file(GLOB _test_ffmpeg_dlls "${FFmpeg_BIN_DIR}/*.dll")
    foreach(_dll IN LISTS _test_ffmpeg_dlls)
      add_custom_command(TARGET nope_music_decoder_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_dll}" "$<TARGET_FILE_DIR:nope_music_decoder_test>")
    endforeach()
  endif()
endif()
