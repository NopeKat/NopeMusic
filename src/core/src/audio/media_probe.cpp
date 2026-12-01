#include "audio/media_probe.h"

#ifdef NOPEMUSIC_WITH_FFMPEG

#include <cstdlib>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/samplefmt.h>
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

std::string ExtensionForCodec(AVCodecID codec_id) {
  switch (codec_id) {
    case AV_CODEC_ID_MJPEG:
      return ".jpg";
    case AV_CODEC_ID_PNG:
      return ".png";
    case AV_CODEC_ID_WEBP:
      return ".webp";
    case AV_CODEC_ID_BMP:
      return ".bmp";
    case AV_CODEC_ID_GIF:
      return ".gif";
    default:
      return ".bin";
  }
}

void ReadAttachedPicture(AVFormatContext* format, CoverArt* cover) {
  for (unsigned int i = 0; i < format->nb_streams; ++i) {
    const AVStream* stream = format->streams[i];
    if ((stream->disposition & AV_DISPOSITION_ATTACHED_PIC) == 0) {
      continue;
    }
    const AVPacket& packet = stream->attached_pic;
    if (packet.data == nullptr || packet.size <= 0) {
      continue;
    }

    cover->data.assign(packet.data, packet.data + packet.size);
    cover->extension = ExtensionForCodec(stream->codecpar->codec_id);

    const AVCodec* decoder = avcodec_find_decoder(stream->codecpar->codec_id);
    if (decoder != nullptr) {
      AVCodecContext* context = avcodec_alloc_context3(decoder);
      if (context != nullptr) {
        if (avcodec_open2(context, decoder, nullptr) >= 0 &&
            avcodec_send_packet(context, &packet) >= 0) {
          AVFrame* frame = av_frame_alloc();
          if (frame != nullptr &&
              avcodec_receive_frame(context, frame) >= 0) {
            cover->width = frame->width;
            cover->height = frame->height;
          }
          av_frame_free(&frame);
        }
        avcodec_free_context(&context);
      }
    }
    return;
  }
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
    metadata.sample_rate = stream->codecpar->sample_rate > 0
                               ? stream->codecpar->sample_rate
                               : 0;
    const AVCodecParameters* parameters = stream->codecpar;
    if (parameters->bits_per_raw_sample > 0) {
      metadata.bits_per_sample = parameters->bits_per_raw_sample;
    } else if (parameters->bits_per_coded_sample > 0) {
      metadata.bits_per_sample = parameters->bits_per_coded_sample;
    } else if (parameters->format >= 0) {
      metadata.bits_per_sample =
          av_get_bytes_per_sample(static_cast<AVSampleFormat>(parameters->format)) *
          8;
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
    metadata.lyrics = TagValue(tags, "lyrics");
    if (metadata.lyrics.empty()) {
      metadata.lyrics = TagValue(tags, "unsyncedlyrics");
    }
    if (metadata.lyrics.empty()) {
      metadata.lyrics = TagValue(stream->metadata, "lyrics");
    }

    std::string date = TagValue(tags, "date");
    if (date.empty()) {
      date = TagValue(tags, "year");
    }
    metadata.year = LeadingInt(date);

    ReadAttachedPicture(format, &metadata.cover);

    *out = std::move(metadata);
    ok = true;
  } while (false);

  avformat_close_input(&format);
  return ok;
}

bool ReadTrackStreamInfo(const char* path_utf8, TrackStreamInfo* out) {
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
    const AVCodecParameters* parameters = stream->codecpar;

    TrackStreamInfo info;
    if (format->iformat != nullptr && format->iformat->long_name != nullptr) {
      info.container = format->iformat->long_name;
    } else if (format->iformat != nullptr &&
               format->iformat->name != nullptr) {
      info.container = format->iformat->name;
    }
    const char* codec_name = avcodec_get_name(parameters->codec_id);
    if (codec_name != nullptr) {
      info.codec = codec_name;
    }

    info.sample_rate = parameters->sample_rate > 0 ? parameters->sample_rate : 0;
    info.channel_count =
        parameters->ch_layout.nb_channels > 0 ? parameters->ch_layout.nb_channels : 0;
    // Lossless formats report the real word length; for lossy streams fall
    // back to the coded sample size and finally to the sample format width.
    if (parameters->bits_per_raw_sample > 0) {
      info.bits_per_sample = parameters->bits_per_raw_sample;
    } else if (parameters->bits_per_coded_sample > 0) {
      info.bits_per_sample = parameters->bits_per_coded_sample;
    } else if (parameters->format >= 0) {
      info.bits_per_sample =
          av_get_bytes_per_sample(static_cast<AVSampleFormat>(parameters->format)) *
          8;
    }

    info.bit_rate = parameters->bit_rate > 0 ? parameters->bit_rate
                                             : format->bit_rate;
    if (format->duration != AV_NOPTS_VALUE) {
      info.duration_ms = av_rescale(format->duration, 1000, AV_TIME_BASE);
    } else if (stream->duration != AV_NOPTS_VALUE) {
      info.duration_ms = av_rescale_q(stream->duration, stream->time_base,
                                      AVRational{1, 1000});
    }
    if (format->pb != nullptr) {
      info.file_size = avio_size(format->pb);
    }

    *out = std::move(info);
    ok = true;
  } while (false);

  avformat_close_input(&format);
  return ok;
}

}  // namespace nope::music

#else

namespace nope::music {

bool ReadTrackMetadata(const char*, TrackMetadata*) { return false; }

bool ReadTrackStreamInfo(const char*, TrackStreamInfo*) { return false; }

}  // namespace nope::music

#endif  // NOPEMUSIC_WITH_FFMPEG
