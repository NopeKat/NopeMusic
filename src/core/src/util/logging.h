#pragma once

#include <string>

#include "log.h"

namespace nope::music {

enum class LogLevel {
  kDebug = 0,
  kInfo = 1,
  kWarn = 2,
  kError = 3
};

void SetLogCallback(nope_music_log_callback callback, void* user_data);
void Log(LogLevel level, const std::string& message);

}  // namespace nope::music
