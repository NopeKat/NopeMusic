#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum nope_music_status {
  NOPE_MUSIC_OK = 0,
  NOPE_MUSIC_ERROR_INVALID_ARGUMENT = 1,
  NOPE_MUSIC_ERROR_INVALID_STATE = 2,
  NOPE_MUSIC_ERROR_NOT_IMPLEMENTED = 3,
  NOPE_MUSIC_ERROR_OUT_OF_MEMORY = 4,
  NOPE_MUSIC_ERROR_INTERNAL = 5,
  NOPE_MUSIC_ERROR_IO = 6,
  NOPE_MUSIC_ERROR_CANCELLED = 7
} nope_music_status;

const char* nope_music_status_message(nope_music_status status);

#ifdef __cplusplus
}
#endif
