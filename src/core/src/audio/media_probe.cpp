#include "audio/media_probe.h"

#ifdef NOPE_MUSIC_WITH_FFMPEG

#include <cstdlib>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}

namespace nope::music {

namespace {

std::string TagValue(AVDictionary* metadata, const char* key) {
  if (metadata == nullptr) {
    return std::string();
  }
  const AVDictionaryEntry* entry =
      av_dict_get(metadata, key, nullptr, AV_DICT_IGNORE_SUFFIX);
  if (entry == nullptr || entry->value == nullptr) {
    return std::string();
  }
  return entry->value;
}

int LeadingInt(const std::string& value) {
  return std::atoi(value.c_str());
}

}  // namespace

bool ReadTrackMetadata(const char* path_utf8, TrackMetadata* out) {
  if (path_utf8 == nullptr || out == nullptr) {
    return false;
  }

  av_log_set_level(AV_LOG_QUIET);

  AVFormatContext* format = nullptr;
  if (avformat_open_input(&format, path_utf8, nullptr, nullptr) < 0 ||
      format == nullptr) {
    return false;
  }

  bool ok = false;
  do {
    if (avformat_find_stream_info(format, nullptr) < 0) {
      break;
    }
    const int stream_index =
        av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (stream_index < 0) {
      break;
    }
    const AVStream* stream = format->streams[stream_index];

    TrackMetadata metadata;
    const char* codec_name = avcodec_get_name(stream->codecpar->codec_id);
    if (codec_name != nullptr) {
      metadata.codec = codec_name;
    }

    if (format->duration != AV_NOPTS_VALUE) {
      metadata.duration_ms =
          av_rescale(format->duration, 1000, AV_TIME_BASE);
    } else if (stream->duration != AV_NOPTS_VALUE) {
      metadata.duration_ms = av_rescale_q(stream->duration, stream->time_base,
                                          AVRational{1, 1000});
    }

    AVDictionary* tags = format->metadata;
    metadata.title = TagValue(tags, "title");
    metadata.artist = TagValue(tags, "artist");
    metadata.album = TagValue(tags, "album");
    metadata.track_no = LeadingInt(TagValue(tags, "track"));
    metadata.disc_no = LeadingInt(TagValue(tags, "disc"));

    std::string date = TagValue(tags, "date");
    if (date.empty()) {
      date = TagValue(tags, "year");
    }
    metadata.year = LeadingInt(date);

    *out = metadata;
    ok = true;
  } while (false);

  avformat_close_input(&format);
  return ok;
}

}  // namespace nope::music

#else

namespace nope::music {

bool ReadTrackMetadata(const char*, TrackMetadata*) { return false; }

}  // namespace nope::music

#endif  // NOPE_MUSIC_WITH_FFMPEG
