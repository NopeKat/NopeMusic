#include "status.h"

extern "C" const char* nope_music_status_message(nope_music_status status) {
  switch (status) {
    case NOPE_MUSIC_OK:
      return "ok";
    case NOPE_MUSIC_ERROR_INVALID_ARGUMENT:
      return "invalid argument";
    case NOPE_MUSIC_ERROR_INVALID_STATE:
      return "invalid state";
    case NOPE_MUSIC_ERROR_NOT_IMPLEMENTED:
      return "not implemented";
    case NOPE_MUSIC_ERROR_OUT_OF_MEMORY:
      return "out of memory";
    case NOPE_MUSIC_ERROR_INTERNAL:
      return "internal error";
    case NOPE_MUSIC_ERROR_IO:
      return "io error";
    case NOPE_MUSIC_ERROR_CANCELLED:
      return "cancelled";
    default:
      return "unknown status";
  }
}
