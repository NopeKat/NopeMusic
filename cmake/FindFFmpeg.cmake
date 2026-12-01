# Find the fixed, locally cached FFmpeg prebuilt product.
#
# The dependency layout is .deps/install/<target>/{include,lib,bin}, where
# <target> follows the "windows-x64" convention. No system-wide search is
# performed: builds must use the pinned product described by the project docs.
#
# Result variables:
#   FFmpeg_FOUND
#   FFmpeg_INCLUDE_DIR
#   FFmpeg_<component>_LIBRARY   (avcodec, avformat, avutil, swresample, ...)
#   FFmpeg_LIBRARIES
#   FFmpeg_BIN_DIR

set(_ffmpeg_target "${FFMPEG_TARGET}")
if(NOT _ffmpeg_target)
  if(WIN32)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      set(_ffmpeg_target "windows-x64")
    else()
      set(_ffmpeg_target "windows-x86")
    endif()
  elseif(APPLE)
    set(_ffmpeg_target "darwin-arm64")
  else()
    set(_ffmpeg_target "linux-x64")
  endif()
endif()

set(_ffmpeg_root "${PROJECT_SOURCE_DIR}/.deps/install/${_ffmpeg_target}")

find_path(FFmpeg_INCLUDE_DIR
  NAMES libavcodec/avcodec.h
  PATHS "${_ffmpeg_root}/include"
  NO_DEFAULT_PATH
)

set(_ffmpeg_components avcodec avformat avutil swresample swscale)
set(FFmpeg_LIBRARIES "")

foreach(_component IN LISTS _ffmpeg_components)
  string(TOUPPER "${_component}" _component_upper)
  find_library(FFmpeg_${_component_upper}_LIBRARY
    NAMES ${_component}
    PATHS "${_ffmpeg_root}/lib"
    NO_DEFAULT_PATH
  )
  if(FFmpeg_${_component_upper}_LIBRARY)
    list(APPEND FFmpeg_LIBRARIES "${FFmpeg_${_component_upper}_LIBRARY}")
  endif()
endforeach()

if(WIN32)
  set(FFmpeg_BIN_DIR "${_ffmpeg_root}/bin")
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(FFmpeg
  REQUIRED_VARS FFmpeg_INCLUDE_DIR FFmpeg_LIBRARIES
)

mark_as_advanced(
  FFmpeg_INCLUDE_DIR
  FFmpeg_AVCODEC_LIBRARY
  FFmpeg_AVFORMAT_LIBRARY
  FFmpeg_AVUTIL_LIBRARY
  FFmpeg_SWRESAMPLE_LIBRARY
  FFmpeg_SWSCALE_LIBRARY
)
