#include "audio/resampler.h"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}

namespace nope::music {

struct AudioResampler::Impl {
  SwrContext* context = nullptr;
  int output_channels = 0;
};

AudioResampler::AudioResampler() : impl_(new Impl()) {}

AudioResampler::~AudioResampler() {
  if (impl_->context != nullptr) {
    swr_free(&impl_->context);
  }
  delete impl_;
}

bool AudioResampler::is_configured() const {
  return impl_->context != nullptr;
}

bool AudioResampler::Configure(int input_rate, int input_channels,
                               int output_rate, int output_channels) {
  if (input_rate <= 0 || input_channels <= 0 || output_rate <= 0 ||
      output_channels <= 0) {
    return false;
  }

  if (impl_->context != nullptr) {
    swr_free(&impl_->context);
  }
  impl_->output_channels = 0;

  AVChannelLayout input_layout;
  AVChannelLayout output_layout;
  av_channel_layout_default(&input_layout, input_channels);
  av_channel_layout_default(&output_layout, output_channels);

  const int result = swr_alloc_set_opts2(
      &impl_->context, &output_layout, AV_SAMPLE_FMT_FLT, output_rate,
      &input_layout, AV_SAMPLE_FMT_FLT, input_rate, 0, nullptr);
  av_channel_layout_uninit(&input_layout);
  av_channel_layout_uninit(&output_layout);

  if (result < 0 || impl_->context == nullptr) {
    return false;
  }
  if (swr_init(impl_->context) < 0) {
    swr_free(&impl_->context);
    return false;
  }

  impl_->output_channels = output_channels;
  return true;
}

void AudioResampler::Process(const float* input, std::size_t input_frames,
                             std::vector<float>* output) {
  if (impl_->context == nullptr || input == nullptr || output == nullptr ||
      input_frames == 0) {
    return;
  }

  const int out_capacity = swr_get_out_samples(
      impl_->context, static_cast<int>(input_frames));
  if (out_capacity <= 0) {
    return;
  }

  const std::size_t offset = output->size();
  output->resize(offset + static_cast<std::size_t>(out_capacity) *
                              static_cast<std::size_t>(impl_->output_channels));

  std::uint8_t* destinations[] = {
      reinterpret_cast<std::uint8_t*>(output->data() + offset)};
  const std::uint8_t* sources[] = {
      reinterpret_cast<const std::uint8_t*>(input)};
  const int converted =
      swr_convert(impl_->context, destinations, out_capacity, sources,
                  static_cast<int>(input_frames));
  if (converted <= 0) {
    output->resize(offset);
    return;
  }
  output->resize(offset + static_cast<std::size_t>(converted) *
                             static_cast<std::size_t>(impl_->output_channels));
}

void AudioResampler::Flush(std::vector<float>* output) {
  if (impl_->context == nullptr || output == nullptr) {
    return;
  }

  const int out_capacity = swr_get_out_samples(impl_->context, 0);
  if (out_capacity <= 0) {
    return;
  }

  const std::size_t offset = output->size();
  output->resize(offset + static_cast<std::size_t>(out_capacity) *
                              static_cast<std::size_t>(impl_->output_channels));

  std::uint8_t* destinations[] = {
      reinterpret_cast<std::uint8_t*>(output->data() + offset)};
  const int converted = swr_convert(impl_->context, destinations, out_capacity,
                                    nullptr, 0);
  if (converted <= 0) {
    output->resize(offset);
    return;
  }
  output->resize(offset + static_cast<std::size_t>(converted) *
                             static_cast<std::size_t>(impl_->output_channels));
}

}  // namespace nope::music
