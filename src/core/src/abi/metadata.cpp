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

namespace {

// Copies UTF-8 text into a fixed ABI buffer and reports truncation through the
// flags word so the shell can tell "empty" from "cut off".
void CopyText(char* destination, std::size_t capacity, const std::string& text,
              uint32_t bit, uint32_t* flags) {
  const std::size_t copy = std::min<std::size_t>(text.size(), capacity - 1);
  if (copy > 0) {
    std::memcpy(destination, text.data(), copy);
  }
  destination[copy] = '\0';
  if (text.size() > copy) {
    *flags |= bit;
  }
}

}  // namespace

extern "C" nopemusic_status nopemusic_track_read_stream_info(
    const char* path_utf8, nopemusic_track_stream* out_info) {
  if (path_utf8 == nullptr || out_info == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (out_info->struct_size < sizeof(nopemusic_track_stream)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

#ifndef NOPEMUSIC_WITH_FFMPEG
  return NOPEMUSIC_ERROR_NOT_IMPLEMENTED;
#else
  nope::music::TrackStreamInfo info;
  if (!nope::music::ReadTrackStreamInfo(path_utf8, &info)) {
    return NOPEMUSIC_ERROR_IO;
  }

  out_info->flags = 0;
  CopyText(out_info->container, sizeof(out_info->container), info.container,
           1u, &out_info->flags);
  CopyText(out_info->codec, sizeof(out_info->codec), info.codec, 2u,
           &out_info->flags);
  out_info->duration_ms = info.duration_ms;
  out_info->bit_rate = info.bit_rate;
  out_info->file_size = info.file_size;
  out_info->sample_rate = info.sample_rate;
  out_info->channel_count = info.channel_count;
  out_info->bits_per_sample = info.bits_per_sample;
  return NOPEMUSIC_OK;
#endif
}
