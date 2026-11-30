#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum nopemusic_status {
  NOPEMUSIC_OK = 0,
  NOPEMUSIC_ERROR_INVALID_ARGUMENT = 1,
  NOPEMUSIC_ERROR_INVALID_STATE = 2,
  NOPEMUSIC_ERROR_NOT_IMPLEMENTED = 3,
  NOPEMUSIC_ERROR_OUT_OF_MEMORY = 4,
  NOPEMUSIC_ERROR_INTERNAL = 5,
  NOPEMUSIC_ERROR_IO = 6,
  NOPEMUSIC_ERROR_CANCELLED = 7
} nopemusic_status;

const char* nopemusic_status_message(nopemusic_status status);

#ifdef __cplusplus
}
#endif
