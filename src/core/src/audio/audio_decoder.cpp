#include "audio_decoder.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

#include "util/logging.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/log.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}

namespace nope::music {

namespace {

const char* AvErrorString(int error) {
  static thread_local char buffer[AV_ERROR_MAX_STRING_SIZE];
  if (av_strerror(error, buffer, sizeof(buffer)) < 0) {
    return "unknown ffmpeg error";
  }
  return buffer;
}

float ReplayGainDb(AVDictionary* metadata) {
  if (metadata == nullptr) {
    return 0.0f;
  }
  const AVDictionaryEntry* entry =
      av_dict_get(metadata, "replaygain_track_gain", nullptr,
                  AV_DICT_IGNORE_SUFFIX);
  if (entry == nullptr) {
    entry = av_dict_get(metadata, "replaygain_album_gain", nullptr,
                        AV_DICT_IGNORE_SUFFIX);
  }
  if (entry == nullptr || entry->value == nullptr) {
    return 0.0f;
  }
  char* end = nullptr;
  const float gain = std::strtof(entry->value, &end);
  if (end == entry->value) {
    return 0.0f;
  }
  return std::clamp(gain, -24.0f, 24.0f);
}

}  // namespace

struct AudioDecoder::Impl {
  AVFormatContext* format = nullptr;
  AVCodecContext* codec = nullptr;
  SwrContext* resampler = nullptr;
  AVPacket* packet = nullptr;
  AVFrame* frame = nullptr;

  int stream_index = -1;
  int sample_rate = 0;
  int channel_count = 0;
  std::int64_t duration_ms = 0;
  std::string codec_name;
  std::string last_error;

  std::vector<float> pending;
  std::size_t pending_offset_frames = 0;

  // Container duration is the authoritative gapless end point. AAC decoders
  // emit whole 1024-sample blocks, including trailing padding, so cap the
  // stream at the declared duration. The decoder already applies the packet
  // skip-samples side data for the encoder priming block.
  std::int64_t frame_limit = -1;
  std::int64_t frames_emitted = 0;

  bool input_eof = false;
  bool flush_sent = false;
  bool decoder_done = false;
  bool resampler_flushed = false;
  int idle_drain_attempts = 0;
  std::int64_t seek_target_ms = -1;

  int resampler_input_rate = 0;
  int resampler_input_channels = 0;
  int resampler_input_format = -1;

  void SetError(const std::string& message) {
    last_error = message;
    Log(LogLevel::kError, "decoder: " + message);
  }

  std::size_t PendingFrames() const {
    if (channel_count <= 0) {
      return 0;
    }
    return pending.size() / static_cast<std::size_t>(channel_count) -
           pending_offset_frames;
  }

  void ResetPending() {
    pending.clear();
    pending_offset_frames = 0;
  }
};

namespace {

bool FlushResampler(AudioDecoder::Impl* impl) {
  if (impl->resampler == nullptr) {
    return true;
  }
  const int capacity = swr_get_out_samples(impl->resampler, 0);
  if (capacity <= 0) {
    return true;
  }

  const std::size_t channels =
      static_cast<std::size_t>(impl->channel_count);
  const std::size_t offset = impl->pending.size();
  impl->pending.resize(offset + static_cast<std::size_t>(capacity) * channels);

  std::uint8_t* destinations[] = {
      reinterpret_cast<std::uint8_t*>(impl->pending.data() + offset)};
  const int converted =
      swr_convert(impl->resampler, destinations, capacity, nullptr, 0);
  if (converted < 0) {
    impl->SetError(std::string("resampler flush failed: ") +
                   AvErrorString(converted));
    impl->pending.resize(offset);
    return false;
  }
  impl->pending.resize(offset + static_cast<std::size_t>(converted) * channels);
  return true;
}

bool EnsureResampler(AudioDecoder::Impl* impl, const AVFrame* frame,
                     int input_channels, int input_format) {
  if (impl->resampler != nullptr &&
      impl->resampler_input_rate == frame->sample_rate &&
      impl->resampler_input_channels == input_channels &&
      impl->resampler_input_format == input_format) {
    return true;
  }

  if (impl->resampler != nullptr) {
    if (!FlushResampler(impl)) {
      return false;
    }
    swr_free(&impl->resampler);
  }

  AVChannelLayout input_layout;
  if (frame->ch_layout.nb_channels > 0) {
    input_layout = frame->ch_layout;
  } else {
    av_channel_layout_default(&input_layout, input_channels);
  }
  AVChannelLayout output_layout;
  av_channel_layout_default(&output_layout, impl->channel_count);

  const int result = swr_alloc_set_opts2(
      &impl->resampler, &output_layout, AV_SAMPLE_FMT_FLT, impl->sample_rate,
      &input_layout, static_cast<AVSampleFormat>(input_format),
      frame->sample_rate, 0, nullptr);

  if (frame->ch_layout.nb_channels == 0) {
    av_channel_layout_uninit(&input_layout);
  }
  av_channel_layout_uninit(&output_layout);

  if (result < 0 || impl->resampler == nullptr) {
    impl->SetError(std::string("resampler setup failed: ") +
                   AvErrorString(result));
    return false;
  }
  if (swr_init(impl->resampler) < 0) {
    impl->SetError("resampler init failed");
    swr_free(&impl->resampler);
    return false;
  }

  impl->resampler_input_rate = frame->sample_rate;
  impl->resampler_input_channels = input_channels;
  impl->resampler_input_format = input_format;
  return true;
}

bool AppendFrame(AudioDecoder::Impl* impl) {
  const AVFrame* frame = impl->frame;
  const int input_channels = frame->ch_layout.nb_channels > 0
                                 ? frame->ch_layout.nb_channels
                                 : impl->channel_count;
  if (frame->sample_rate <= 0 || input_channels <= 0) {
    impl->SetError("decoded frame has no usable format");
    return false;
  }

  if (!EnsureResampler(impl, frame, input_channels, frame->format)) {
    return false;
  }

  const int capacity = swr_get_out_samples(impl->resampler, frame->nb_samples);
  if (capacity <= 0) {
    return true;
  }

  const std::size_t channels =
      static_cast<std::size_t>(impl->channel_count);
  const std::size_t offset = impl->pending.size();
  impl->pending.resize(offset + static_cast<std::size_t>(capacity) * channels);

  std::uint8_t* destinations[] = {
      reinterpret_cast<std::uint8_t*>(impl->pending.data() + offset)};
  const std::uint8_t** sources =
      const_cast<const std::uint8_t**>(frame->extended_data);
  const int converted = swr_convert(impl->resampler, destinations, capacity,
                                    sources, frame->nb_samples);
  if (converted < 0) {
    impl->SetError(std::string("sample conversion failed: ") +
                   AvErrorString(converted));
    impl->pending.resize(offset);
    return false;
  }
  impl->pending.resize(offset + static_cast<std::size_t>(converted) * channels);

  if (impl->seek_target_ms >= 0) {
    std::int64_t frame_start_ms = -1;
    if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
      frame_start_ms = av_rescale_q(
          frame->best_effort_timestamp,
          impl->format->streams[impl->stream_index]->time_base,
          AVRational{1, 1000});
    }
    const std::int64_t frame_ms =
        impl->sample_rate > 0
            ? static_cast<std::int64_t>(frame->nb_samples) * 1000 /
                  impl->sample_rate
            : 0;

    int drop_frames = 0;
    if (frame_start_ms >= 0) {
      if (frame_start_ms + frame_ms <= impl->seek_target_ms) {
        drop_frames = converted;
      } else if (frame_start_ms < impl->seek_target_ms) {
        const std::int64_t delta = impl->seek_target_ms - frame_start_ms;
        const std::int64_t leading = delta * impl->sample_rate / 1000;
        drop_frames = leading > converted ? converted
                                          : static_cast<int>(leading);
      }
      if (frame_start_ms + frame_ms > impl->seek_target_ms) {
        impl->seek_target_ms = -1;
      }
    } else {
      // No timestamp to compare against; accept this frame as the landing one.
      impl->seek_target_ms = -1;
    }

    if (drop_frames > 0) {
      const auto begin = impl->pending.begin() +
                         static_cast<std::ptrdiff_t>(offset);
      impl->pending.erase(
          begin,
          begin + static_cast<std::ptrdiff_t>(drop_frames * channels));
    }
  }

  return true;
}

// Receives all frames the codec has ready. Returns false on a real error.
// Sets decoder_done when the decoder reports EOF.
bool DrainFrames(AudioDecoder::Impl* impl, std::size_t* frames_added) {
  while (true) {
    const int result = avcodec_receive_frame(impl->codec, impl->frame);
    if (result == AVERROR(EAGAIN)) {
      return true;
    }
    if (result == AVERROR_EOF) {
      impl->decoder_done = true;
      return true;
    }
    if (result < 0) {
      impl->SetError(std::string("receive frame failed: ") +
                     AvErrorString(result));
      return false;
    }

    const std::size_t before = impl->pending.size();
    const bool ok = AppendFrame(impl);
    av_frame_unref(impl->frame);
    if (!ok) {
      return false;
    }
    if (frames_added != nullptr) {
      *frames_added += impl->pending.size() - before;
    }
  }
}

// Sends a packet, draining ready frames when the codec asks for more input.
bool SendPacket(AudioDecoder::Impl* impl, AVPacket* packet) {
  while (true) {
    const int result = avcodec_send_packet(impl->codec, packet);
    if (result == AVERROR(EAGAIN)) {
      if (!DrainFrames(impl, nullptr)) {
        return false;
      }
      continue;
    }
    if (result < 0) {
      impl->SetError(std::string("send packet failed: ") +
                     AvErrorString(result));
      return false;
    }
    return true;
  }
}

}  // namespace

AudioDecoder::AudioDecoder() : impl_(new Impl()) {}

AudioDecoder::~AudioDecoder() {
  Close();
  delete impl_;
}

const std::string& AudioDecoder::LastError() const {
  return impl_->last_error;
}

bool AudioDecoder::is_open() const { return impl_->format != nullptr; }

nopemusic_status AudioDecoder::Open(const char* path, AudioInfo* info) {
  Close();
  impl_->last_error.clear();
  av_log_set_level(AV_LOG_QUIET);

  if (path == nullptr || info == nullptr) {
    impl_->SetError("null argument");
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  if (avformat_open_input(&impl_->format, path, nullptr, nullptr) < 0 ||
      impl_->format == nullptr) {
    impl_->format = nullptr;
    impl_->SetError("open input failed");
    return NOPEMUSIC_ERROR_IO;
  }

  if (avformat_find_stream_info(impl_->format, nullptr) < 0) {
    impl_->SetError("find stream info failed");
    Close();
    return NOPEMUSIC_ERROR_IO;
  }

  const AVCodec* codec = nullptr;
  impl_->stream_index = av_find_best_stream(
      impl_->format, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
  if (impl_->stream_index < 0 || codec == nullptr) {
    impl_->SetError("no audio stream found");
    Close();
    return NOPEMUSIC_ERROR_IO;
  }

  impl_->codec = avcodec_alloc_context3(codec);
  if (impl_->codec == nullptr) {
    impl_->SetError("codec context allocation failed");
    Close();
    return NOPEMUSIC_ERROR_OUT_OF_MEMORY;
  }

  const AVStream* stream = impl_->format->streams[impl_->stream_index];
  if (avcodec_parameters_to_context(impl_->codec, stream->codecpar) < 0 ||
      avcodec_open2(impl_->codec, codec, nullptr) < 0) {
    impl_->SetError("open codec failed");
    Close();
    return NOPEMUSIC_ERROR_IO;
  }

  impl_->packet = av_packet_alloc();
  impl_->frame = av_frame_alloc();
  if (impl_->packet == nullptr || impl_->frame == nullptr) {
    impl_->SetError("frame allocation failed");
    Close();
    return NOPEMUSIC_ERROR_OUT_OF_MEMORY;
  }

  impl_->sample_rate = impl_->codec->sample_rate;
  impl_->channel_count = impl_->codec->ch_layout.nb_channels;
  if (impl_->sample_rate <= 0 || impl_->channel_count <= 0) {
    impl_->sample_rate = stream->codecpar->sample_rate;
    impl_->channel_count = stream->codecpar->ch_layout.nb_channels;
  }
  if (impl_->sample_rate <= 0 || impl_->channel_count <= 0) {
    impl_->SetError("stream reports no usable audio format");
    Close();
    return NOPEMUSIC_ERROR_IO;
  }

  const char* codec_name = avcodec_get_name(codec->id);
  impl_->codec_name = codec_name != nullptr ? codec_name : "unknown";

  if (impl_->format->duration != AV_NOPTS_VALUE) {
    impl_->duration_ms =
        av_rescale(impl_->format->duration, 1000, AV_TIME_BASE);
  } else if (stream->duration != AV_NOPTS_VALUE) {
    impl_->duration_ms = av_rescale_q(stream->duration, stream->time_base,
                                      AVRational{1, 1000});
  }

  if (impl_->duration_ms > 0) {
    impl_->frame_limit =
        impl_->duration_ms * impl_->sample_rate / 1000;
  }

  info->sample_rate = impl_->sample_rate;
  info->channel_count = impl_->channel_count;
  info->duration_ms = impl_->duration_ms;
  info->replaygain_db = ReplayGainDb(impl_->format->metadata);
  info->codec_name = impl_->codec_name;
  return NOPEMUSIC_OK;
}

nopemusic_status AudioDecoder::Read(float* destination,
                                     std::size_t max_frames,
                                     std::size_t* frames_out) {
  if (frames_out == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *frames_out = 0;
  if (destination == nullptr && max_frames > 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!is_open()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (max_frames == 0) {
    return NOPEMUSIC_OK;
  }
  if (impl_->frame_limit >= 0 &&
      impl_->frames_emitted >= impl_->frame_limit) {
    return NOPEMUSIC_OK;
  }

  const std::size_t channels = static_cast<std::size_t>(impl_->channel_count);

  while (true) {
    const std::size_t available = impl_->PendingFrames();
    if (available > 0) {
      std::size_t take = available < max_frames ? available : max_frames;
      if (impl_->frame_limit >= 0) {
        const std::int64_t remaining =
            impl_->frame_limit - impl_->frames_emitted;
        if (remaining <= 0) {
          return NOPEMUSIC_OK;
        }
        if (take > static_cast<std::size_t>(remaining)) {
          take = static_cast<std::size_t>(remaining);
        }
      }
      std::memcpy(destination,
                  impl_->pending.data() +
                      impl_->pending_offset_frames * channels,
                  take * channels * sizeof(float));
      impl_->pending_offset_frames += take;
      impl_->frames_emitted += static_cast<std::int64_t>(take);
      *frames_out = take;
      return NOPEMUSIC_OK;
    }

    impl_->ResetPending();

    if (impl_->resampler_flushed) {
      return NOPEMUSIC_OK;
    }

    if (!impl_->input_eof) {
      const int result = av_read_frame(impl_->format, impl_->packet);
      if (result == AVERROR_EOF) {
        impl_->input_eof = true;
      } else if (result < 0) {
        impl_->SetError(std::string("read frame failed: ") +
                        AvErrorString(result));
        return NOPEMUSIC_ERROR_IO;
      } else {
        if (impl_->packet->stream_index == impl_->stream_index) {
          const bool sent = SendPacket(impl_, impl_->packet);
          av_packet_unref(impl_->packet);
          if (!sent) {
            return NOPEMUSIC_ERROR_IO;
          }
        } else {
          av_packet_unref(impl_->packet);
        }
        if (!DrainFrames(impl_, nullptr)) {
          return NOPEMUSIC_ERROR_IO;
        }
        continue;
      }
    }

    if (!impl_->flush_sent) {
      impl_->flush_sent = true;
      if (!SendPacket(impl_, nullptr)) {
        return NOPEMUSIC_ERROR_IO;
      }
      impl_->idle_drain_attempts = 0;
    }

    std::size_t added = 0;
    if (!DrainFrames(impl_, &added)) {
      return NOPEMUSIC_ERROR_IO;
    }

    if (impl_->decoder_done) {
      if (!FlushResampler(impl_)) {
        return NOPEMUSIC_ERROR_IO;
      }
      impl_->resampler_flushed = true;
      continue;
    }

    if (added == 0) {
      ++impl_->idle_drain_attempts;
      if (impl_->idle_drain_attempts > 1000) {
        impl_->SetError("decoder stalled while draining");
        return NOPEMUSIC_ERROR_INTERNAL;
      }
    } else {
      impl_->idle_drain_attempts = 0;
    }
  }
}

nopemusic_status AudioDecoder::Finalize() {
  if (!is_open()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (impl_->resampler_flushed) {
    return NOPEMUSIC_OK;
  }
  if (!FlushResampler(impl_)) {
    return NOPEMUSIC_ERROR_IO;
  }
  impl_->resampler_flushed = true;
  return NOPEMUSIC_OK;
}

nopemusic_status AudioDecoder::Seek(std::int64_t position_ms) {
  if (!is_open()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }

  if (position_ms < 0) {
    position_ms = 0;
  }
  if (impl_->duration_ms > 0 && position_ms > impl_->duration_ms) {
    position_ms = impl_->duration_ms;
  }

  const AVStream* stream = impl_->format->streams[impl_->stream_index];
  const std::int64_t timestamp =
      av_rescale_q(position_ms, AVRational{1, 1000}, stream->time_base);
  if (av_seek_frame(impl_->format, impl_->stream_index, timestamp,
                    AVSEEK_FLAG_BACKWARD) < 0) {
    impl_->SetError("seek failed");
    return NOPEMUSIC_ERROR_IO;
  }

  avcodec_flush_buffers(impl_->codec);
  if (impl_->resampler != nullptr) {
    // Drop the resampler tail: it belongs to audio before the target and must
    // not leak into the new position.
    swr_free(&impl_->resampler);
  }
  impl_->resampler_input_rate = 0;
  impl_->resampler_input_channels = 0;
  impl_->resampler_input_format = -1;

  impl_->pending.clear();
  impl_->pending_offset_frames = 0;
  impl_->frames_emitted = position_ms * impl_->sample_rate / 1000;
  impl_->input_eof = false;
  impl_->flush_sent = false;
  impl_->decoder_done = false;
  impl_->resampler_flushed = false;
  impl_->idle_drain_attempts = 0;
  if (impl_->packet != nullptr) {
    av_packet_unref(impl_->packet);
  }
  impl_->seek_target_ms = position_ms;
  return NOPEMUSIC_OK;
}

void AudioDecoder::Close() {
  if (impl_->resampler != nullptr) {
    swr_free(&impl_->resampler);
  }
  if (impl_->frame != nullptr) {
    av_frame_free(&impl_->frame);
  }
  if (impl_->packet != nullptr) {
    av_packet_free(&impl_->packet);
  }
  if (impl_->codec != nullptr) {
    avcodec_free_context(&impl_->codec);
  }
  if (impl_->format != nullptr) {
    avformat_close_input(&impl_->format);
  }

  impl_->stream_index = -1;
  impl_->sample_rate = 0;
  impl_->channel_count = 0;
  impl_->duration_ms = 0;
  impl_->codec_name.clear();
  impl_->pending.clear();
  impl_->pending_offset_frames = 0;
  impl_->frame_limit = -1;
  impl_->frames_emitted = 0;
  impl_->input_eof = false;
  impl_->flush_sent = false;
  impl_->decoder_done = false;
  impl_->resampler_flushed = false;
  impl_->idle_drain_attempts = 0;
  impl_->resampler_input_rate = 0;
  impl_->resampler_input_channels = 0;
  impl_->resampler_input_format = -1;
  impl_->seek_target_ms = -1;
}

nopemusic_status AudioDecoder::DecodeFile(const char* path,
                                           DecodedAudio* output) {
  if (output == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  AudioInfo info;
  nopemusic_status status = Open(path, &info);
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  constexpr std::size_t kChunkFrames = 8192;
  std::vector<float> chunk(
      kChunkFrames * static_cast<std::size_t>(info.channel_count));

  DecodedAudio decoded;
  decoded.sample_rate = info.sample_rate;
  decoded.channel_count = info.channel_count;
  decoded.duration_ms = info.duration_ms;
  decoded.codec_name = info.codec_name;

  while (true) {
    std::size_t frames = 0;
    status = Read(chunk.data(), kChunkFrames, &frames);
    if (status != NOPEMUSIC_OK) {
      Close();
      return status;
    }
    if (frames == 0) {
      break;
    }
    decoded.samples.insert(
        decoded.samples.end(), chunk.begin(),
        chunk.begin() + static_cast<std::ptrdiff_t>(
                             frames * static_cast<std::size_t>(info.channel_count)));
  }

  status = Finalize();
  Close();
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  *output = std::move(decoded);
  return NOPEMUSIC_OK;
}

}  // namespace nope::music
