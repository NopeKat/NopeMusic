#include "audio_decoder.h"

#include <cstring>
#include <string>
#include <utility>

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

}  // namespace

struct AudioDecoder::Impl {
  std::string last_error;

  void SetError(const std::string& message) { last_error = message; }
};

AudioDecoder::AudioDecoder() : impl_(new Impl()) {}

AudioDecoder::~AudioDecoder() { delete impl_; }

const std::string& AudioDecoder::LastError() const { return impl_->last_error; }

nope_music_status AudioDecoder::DecodeFile(const char* path,
                                           DecodedAudio* output) {
  impl_->last_error.clear();

  // FFmpeg writes diagnostics to stderr by default. Silence them so command
  // output stays machine-readable (the decoder reports errors via status).
  av_log_set_level(AV_LOG_QUIET);

  if (path == nullptr || output == nullptr) {
    impl_->SetError("null argument");
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  AVFormatContext* format = nullptr;
  int result = avformat_open_input(&format, path, nullptr, nullptr);
  if (result < 0 || format == nullptr) {
    impl_->SetError(std::string("open input failed: ") + AvErrorString(result));
    return NOPE_MUSIC_ERROR_IO;
  }

  nope_music_status status = NOPE_MUSIC_OK;

  do {
    result = avformat_find_stream_info(format, nullptr);
    if (result < 0) {
      impl_->SetError(std::string("find stream info failed: ") +
                      AvErrorString(result));
      status = NOPE_MUSIC_ERROR_IO;
      break;
    }

    const AVCodec* codec = nullptr;
    const int stream_index = av_find_best_stream(
        format, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (stream_index < 0 || codec == nullptr) {
      impl_->SetError("no audio stream found");
      status = NOPE_MUSIC_ERROR_IO;
      break;
    }

    AVStream* stream = format->streams[stream_index];
    AVCodecParameters* parameters = stream->codecpar;

    AVCodecContext* context = avcodec_alloc_context3(codec);
    if (context == nullptr) {
      impl_->SetError("codec context allocation failed");
      status = NOPE_MUSIC_ERROR_OUT_OF_MEMORY;
      break;
    }

    auto dispose_context = [&context]() { avcodec_free_context(&context); };

    result = avcodec_parameters_to_context(context, parameters);
    if (result < 0) {
      impl_->SetError(std::string("copy codec parameters failed: ") +
                      AvErrorString(result));
      dispose_context();
      status = NOPE_MUSIC_ERROR_IO;
      break;
    }

    result = avcodec_open2(context, codec, nullptr);
    if (result < 0) {
      impl_->SetError(std::string("open codec failed: ") +
                      AvErrorString(result));
      dispose_context();
      status = NOPE_MUSIC_ERROR_IO;
      break;
    }

    auto dispose_codec = [&context]() { avcodec_free_context(&context); };

    const int sample_rate = context->sample_rate;
    const int channel_count = context->ch_layout.nb_channels;
    const AVChannelLayout* input_layout = &context->ch_layout;

    AVChannelLayout output_layout;
    av_channel_layout_default(&output_layout, channel_count);

    SwrContext* resampler = nullptr;
    result = swr_alloc_set_opts2(&resampler, &output_layout, AV_SAMPLE_FMT_FLT,
                                 sample_rate, input_layout, context->sample_fmt,
                                 sample_rate, 0, nullptr);
    av_channel_layout_uninit(&output_layout);
    if (result < 0 || resampler == nullptr) {
      impl_->SetError(std::string("resampler setup failed: ") +
                      AvErrorString(result));
      dispose_codec();
      status = NOPE_MUSIC_ERROR_INTERNAL;
      break;
    }

    auto dispose_resampler = [&resampler]() { swr_free(&resampler); };

    result = swr_init(resampler);
    if (result < 0) {
      impl_->SetError(std::string("resampler init failed: ") +
                      AvErrorString(result));
      dispose_resampler();
      dispose_codec();
      status = NOPE_MUSIC_ERROR_INTERNAL;
      break;
    }

    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    if (packet == nullptr || frame == nullptr) {
      impl_->SetError("frame allocation failed");
      av_packet_free(&packet);
      av_frame_free(&frame);
      dispose_resampler();
      dispose_codec();
      status = NOPE_MUSIC_ERROR_OUT_OF_MEMORY;
      break;
    }

    auto dispose_frames = [&packet, &frame]() {
      av_packet_free(&packet);
      av_frame_free(&frame);
    };

    DecodedAudio decoded;
    decoded.sample_rate = sample_rate;
    decoded.channel_count = channel_count;
    const char* codec_name = avcodec_get_name(codec->id);
    decoded.codec_name = codec_name != nullptr ? codec_name : "unknown";

    if (format->duration != AV_NOPTS_VALUE) {
      decoded.duration_ms = static_cast<std::int64_t>(
          av_rescale(format->duration, 1000, AV_TIME_BASE));
    }

    bool decode_failed = false;
    while (av_read_frame(format, packet) >= 0) {
      if (packet->stream_index != stream_index) {
        av_packet_unref(packet);
        continue;
      }

      result = avcodec_send_packet(context, packet);
      av_packet_unref(packet);
      if (result < 0) {
        impl_->SetError(std::string("send packet failed: ") +
                        AvErrorString(result));
        decode_failed = true;
        break;
      }

      while (true) {
        result = avcodec_receive_frame(context, frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
          break;
        }
        if (result < 0) {
          impl_->SetError(std::string("receive frame failed: ") +
                          AvErrorString(result));
          decode_failed = true;
          break;
        }

        const int out_samples = swr_get_out_samples(resampler, frame->nb_samples);
        if (out_samples < 0) {
          impl_->SetError("resampler size query failed");
          decode_failed = true;
          break;
        }

        std::vector<float> buffer(static_cast<std::size_t>(out_samples) *
                                  static_cast<std::size_t>(channel_count));
        uint8_t* destinations[] = {
            reinterpret_cast<uint8_t*>(buffer.data())};
        const int converted = swr_convert(
            resampler, destinations, out_samples,
            const_cast<const uint8_t**>(frame->data), frame->nb_samples);
        if (converted < 0) {
          impl_->SetError(std::string("sample conversion failed: ") +
                          AvErrorString(converted));
          decode_failed = true;
          break;
        }

        decoded.samples.insert(
            decoded.samples.end(), buffer.begin(),
            buffer.begin() +
                static_cast<std::size_t>(converted) *
                    static_cast<std::size_t>(channel_count));
        av_frame_unref(frame);
      }
      if (decode_failed) {
        break;
      }
    }

    if (!decode_failed) {
      int flushed = swr_get_out_samples(resampler, 0);
      if (flushed > 0) {
        std::vector<float> buffer(static_cast<std::size_t>(flushed) *
                                  static_cast<std::size_t>(channel_count));
        uint8_t* destinations[] = {
            reinterpret_cast<uint8_t*>(buffer.data())};
        const int converted =
            swr_convert(resampler, destinations, flushed, nullptr, 0);
        if (converted > 0) {
          decoded.samples.insert(
              decoded.samples.end(), buffer.begin(),
              buffer.begin() +
                  static_cast<std::size_t>(converted) *
                      static_cast<std::size_t>(channel_count));
        }
      }
    }

    dispose_frames();
    dispose_resampler();
    dispose_codec();

    if (decode_failed) {
      status = NOPE_MUSIC_ERROR_IO;
      break;
    }

    *output = std::move(decoded);
  } while (false);

  avformat_close_input(&format);
  return status;
}

}  // namespace nope::music
