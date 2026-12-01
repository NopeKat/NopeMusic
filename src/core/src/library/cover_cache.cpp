#include "library/cover_cache.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace nope::music {

namespace {

namespace fs = std::filesystem;

fs::path Utf8Path(const std::string& value) {
  return fs::path(std::u8string(
      reinterpret_cast<const char8_t*>(value.data()), value.size()));
}

bool WriteFile(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  if (!stream) {
    return false;
  }
  stream.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
  return stream.good();
}

AVCodecID DetectImageCodec(const std::vector<std::uint8_t>& input) {
  if (input.size() >= 2 && input[0] == 0xFF && input[1] == 0xD8) {
    return AV_CODEC_ID_MJPEG;
  }
  if (input.size() >= 8 && input[0] == 0x89 && input[1] == 0x50 &&
      input[2] == 0x4E && input[3] == 0x47) {
    return AV_CODEC_ID_PNG;
  }
  if (input.size() >= 12 && std::memcmp(input.data(), "RIFF", 4) == 0 &&
      std::memcmp(input.data() + 8, "WEBP", 4) == 0) {
    return AV_CODEC_ID_WEBP;
  }
  if (input.size() >= 6 && std::memcmp(input.data(), "GIF8", 4) == 0) {
    return AV_CODEC_ID_GIF;
  }
  if (input.size() >= 2 && input[0] == 'B' && input[1] == 'M') {
    return AV_CODEC_ID_BMP;
  }
  return AV_CODEC_ID_NONE;
}

bool DecodeCover(const std::vector<std::uint8_t>& input, AVFrame** output) {
  const AVCodecID codec_id = DetectImageCodec(input);
  const AVCodec* decoder = codec_id == AV_CODEC_ID_NONE
                               ? nullptr
                               : avcodec_find_decoder(codec_id);
  if (decoder == nullptr) {
    return false;
  }

  AVCodecContext* context = avcodec_alloc_context3(decoder);
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  bool ok = false;

  if (context != nullptr && packet != nullptr && frame != nullptr &&
      avcodec_open2(context, decoder, nullptr) >= 0 &&
      av_new_packet(packet, static_cast<int>(input.size())) == 0) {
    std::memcpy(packet->data, input.data(), input.size());
    packet->flags |= AV_PKT_FLAG_KEY;
    if (avcodec_send_packet(context, packet) >= 0 &&
        avcodec_receive_frame(context, frame) == 0) {
      ok = true;
    }
  }

  av_packet_free(&packet);
  avcodec_free_context(&context);
  if (!ok) {
    av_frame_free(&frame);
    return false;
  }
  *output = frame;
  return true;
}

bool EncodeWebp(const AVFrame* source, int target_size,
                std::vector<std::uint8_t>* output) {
  const int longest = std::max(source->width, source->height);
  if (longest <= 0) {
    return false;
  }
  const double scale = std::min(
      1.0, static_cast<double>(target_size) / static_cast<double>(longest));
  const int width =
      std::max(1, static_cast<int>(std::lround(source->width * scale)));
  const int height =
      std::max(1, static_cast<int>(std::lround(source->height * scale)));

  const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_WEBP);
  if (codec == nullptr) {
    return false;
  }

  AVFrame* scaled = av_frame_alloc();
  AVCodecContext* context = avcodec_alloc_context3(codec);
  AVPacket* packet = av_packet_alloc();
  SwsContext* sws = nullptr;
  bool ok = false;

  if (scaled != nullptr && context != nullptr && packet != nullptr) {
    scaled->format = AV_PIX_FMT_YUV420P;
    scaled->width = width;
    scaled->height = height;
    scaled->pts = 0;
    if (av_frame_get_buffer(scaled, 32) == 0) {
      sws = sws_getContext(
          source->width, source->height,
          static_cast<AVPixelFormat>(source->format), width, height,
          AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
    }
    if (sws != nullptr) {
      sws_scale(sws, source->data, source->linesize, 0, source->height,
                scaled->data, scaled->linesize);

      context->width = width;
      context->height = height;
      context->pix_fmt = AV_PIX_FMT_YUV420P;
      context->time_base = AVRational{1, 1};
      av_opt_set(context->priv_data, "quality", "80", 0);
      if (avcodec_open2(context, codec, nullptr) >= 0 &&
          avcodec_send_frame(context, scaled) >= 0 &&
          avcodec_send_frame(context, nullptr) >= 0) {
        while (true) {
          const int result = avcodec_receive_packet(context, packet);
          if (result == AVERROR_EOF || result == AVERROR(EAGAIN)) {
            break;
          }
          if (result < 0) {
            break;
          }
          output->insert(output->end(), packet->data,
                         packet->data + packet->size);
          av_packet_unref(packet);
        }
        ok = !output->empty();
      }
    }
  }

  if (sws != nullptr) {
    sws_freeContext(sws);
  }
  av_packet_free(&packet);
  avcodec_free_context(&context);
  av_frame_free(&scaled);
  return ok && !output->empty();
}

}  // namespace

bool BuildCoverCache(const std::vector<std::uint8_t>& input,
                     const std::string& cache_dir, const std::string& base_name,
                     CachedCover* out) {
  if (input.empty() || cache_dir.empty() || base_name.empty() ||
      out == nullptr) {
    return false;
  }

  AVFrame* frame = nullptr;
  if (!DecodeCover(input, &frame)) {
    return false;
  }

  const int width = frame->width;
  const int height = frame->height;
  bool ok = true;
  for (const int size : {512, 128}) {
    std::vector<std::uint8_t> encoded;
    if (!EncodeWebp(frame, size, &encoded)) {
      ok = false;
      break;
    }
    const std::string name =
        base_name + "-" + std::to_string(size) + ".webp";
    if (!WriteFile(Utf8Path(cache_dir) / Utf8Path(name), encoded)) {
      ok = false;
      break;
    }
  }
  av_frame_free(&frame);

  if (!ok) {
    return false;
  }
  out->file_name = base_name + "-512.webp";
  out->width = width;
  out->height = height;
  return true;
}

}  // namespace nope::music
