#include "library.h"

#include <algorithm>
#include <cstring>

#include "audio/media_probe.h"

extern "C" nopemusic_status nopemusic_track_lyrics(const char* path_utf8,
                                                    char* out_lyrics,
                                                    uint32_t capacity,
                                                    uint32_t* out_length) {
  if (path_utf8 == nullptr || out_length == nullptr ||
      (out_lyrics == nullptr && capacity > 0)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

#ifndef NOPEMUSIC_WITH_FFMPEG
  (void)out_lyrics;
  (void)capacity;
  *out_length = 0;
  return NOPEMUSIC_ERROR_NOT_IMPLEMENTED;
#else
  nope::music::TrackMetadata metadata;
  if (!nope::music::ReadTrackMetadata(path_utf8, &metadata)) {
    return NOPEMUSIC_ERROR_IO;
  }

  const uint32_t full_length =
      static_cast<uint32_t>(metadata.lyrics.size());
  *out_length = full_length;
  if (capacity == 0) {
    return NOPEMUSIC_OK;
  }

  const std::size_t copy =
      std::min<std::size_t>(metadata.lyrics.size(), capacity - 1);
  if (copy > 0) {
    std::memcpy(out_lyrics, metadata.lyrics.data(), copy);
  }
  out_lyrics[copy] = '\0';
  return NOPEMUSIC_OK;
#endif
}
