#include "status.h"

extern "C" const char* nopemusic_status_message(nopemusic_status status) {
  switch (status) {
    case NOPEMUSIC_OK:
      return "ok";
    case NOPEMUSIC_ERROR_INVALID_ARGUMENT:
      return "invalid argument";
    case NOPEMUSIC_ERROR_INVALID_STATE:
      return "invalid state";
    case NOPEMUSIC_ERROR_NOT_IMPLEMENTED:
      return "not implemented";
    case NOPEMUSIC_ERROR_OUT_OF_MEMORY:
      return "out of memory";
    case NOPEMUSIC_ERROR_INTERNAL:
      return "internal error";
    case NOPEMUSIC_ERROR_IO:
      return "io error";
    case NOPEMUSIC_ERROR_CANCELLED:
      return "cancelled";
    default:
      return "unknown status";
  }
}
