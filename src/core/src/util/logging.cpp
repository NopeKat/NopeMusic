#include "util/logging.h"

#include <mutex>

#include "status.h"

namespace nope::music {

namespace {

std::mutex g_mutex;
nopemusic_log_callback g_callback = nullptr;
void* g_user_data = nullptr;

}  // namespace

void SetLogCallback(nopemusic_log_callback callback, void* user_data) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_callback = callback;
  g_user_data = user_data;
}

void Log(LogLevel level, const std::string& message) {
  nopemusic_log_callback callback = nullptr;
  void* user_data = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    callback = g_callback;
    user_data = g_user_data;
  }
  if (callback != nullptr) {
    callback(static_cast<int>(level), message.c_str(), user_data);
  }
}

}  // namespace nope::music

extern "C" nopemusic_status nopemusic_set_log_callback(
    nopemusic_log_callback callback, void* user_data) {
  nope::music::SetLogCallback(callback, user_data);
  return NOPEMUSIC_OK;
}
