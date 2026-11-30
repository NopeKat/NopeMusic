#pragma once

#include "status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum nope_music_log_level {
  NOPE_MUSIC_LOG_DEBUG = 0,
  NOPE_MUSIC_LOG_INFO = 1,
  NOPE_MUSIC_LOG_WARN = 2,
  NOPE_MUSIC_LOG_ERROR = 3
} nope_music_log_level;

// Called synchronously on whichever thread produced the message. The pointer
// is only valid for the duration of the call; implementations must not call
// back into the core from this callback.
typedef void (*nope_music_log_callback)(int level, const char* message_utf8,
                                        void* user_data);

// Installs a process-wide log sink. Passing a null callback disables logging.
nope_music_status nope_music_set_log_callback(nope_music_log_callback callback,
                                              void* user_data);

#ifdef __cplusplus
}
#endif
