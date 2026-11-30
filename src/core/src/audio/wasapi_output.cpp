#include "audio/wasapi_output.h"

#ifdef _WIN32

#include <avrt.h>
#include <ksmedia.h>
#include <mmreg.h>

#include "audio/sample_convert.h"

#include <algorithm>
#include <cstring>

namespace nope::music {

namespace {

// 200 ms device buffer keeps latency low while leaving room for scheduling.
constexpr REFERENCE_TIME kBufferDuration100Ns = 2000000;

enum class MixFormatKind { kFloat32, kInt16, kUnsupported };

// The ring buffer stores float32; the audio thread converts to int16 when the
// shared mix format is 16-bit PCM.
MixFormatKind DetectMixFormat(const WAVEFORMATEX* format) {
  if (format == nullptr) {
    return MixFormatKind::kUnsupported;
  }
  if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
    return MixFormatKind::kFloat32;
  }
  if (format->wFormatTag == WAVE_FORMAT_PCM &&
      format->wBitsPerSample == 16) {
    return MixFormatKind::kInt16;
  }
  if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
      format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
    const auto* extended =
        reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
    if (IsEqualGUID(extended->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) !=
        0) {
      return MixFormatKind::kFloat32;
    }
    if (IsEqualGUID(extended->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) != 0 &&
        format->wBitsPerSample == 16) {
      return MixFormatKind::kInt16;
    }
  }
  return MixFormatKind::kUnsupported;
}

}  // namespace

WasapiOutput::~WasapiOutput() { Close(); }

bool WasapiOutput::Open(const OutputFormat& format) {
  Close();

  const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (SUCCEEDED(com)) {
    com_initialized_ = true;
  } else if (com != RPC_E_CHANGED_MODE) {
    return false;
  }

  HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                CLSCTX_ALL, IID_PPV_ARGS(&enumerator_));
  if (FAILED(hr)) {
    Close();
    return false;
  }

  hr = enumerator_->GetDefaultAudioEndpoint(eRender, eConsole, &device_);
  if (FAILED(hr)) {
    Close();
    return false;
  }

  if (!ActivateClient()) {
    Close();
    return false;
  }
  const MixFormatKind mix_kind = DetectMixFormat(mix_format_);
  if (mix_kind == MixFormatKind::kUnsupported) {
    Close();
    return false;
  }

  REFERENCE_TIME duration = kBufferDuration100Ns;
  hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                           AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration, 0,
                           mix_format_, nullptr);
  if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
    UINT32 aligned_frames = 0;
    if (FAILED(client_->GetBufferSize(&aligned_frames)) ||
        mix_format_->nSamplesPerSec == 0) {
      Close();
      return false;
    }
    duration = static_cast<REFERENCE_TIME>(
        10000000.0 * static_cast<double>(aligned_frames) /
            static_cast<double>(mix_format_->nSamplesPerSec) +
        0.5);
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                             AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration, 0,
                             mix_format_, nullptr);
  }
  if (FAILED(hr)) {
    Close();
    return false;
  }

  if (FAILED(client_->GetBufferSize(&buffer_frames_)) || buffer_frames_ == 0) {
    Close();
    return false;
  }

  hr = client_->GetService(IID_PPV_ARGS(&render_));
  if (FAILED(hr)) {
    Close();
    return false;
  }

  event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (event_ == nullptr) {
    Close();
    return false;
  }
  if (FAILED(client_->SetEventHandle(event_))) {
    Close();
    return false;
  }

  format_.sample_rate = static_cast<int>(mix_format_->nSamplesPerSec);
  format_.channel_count = static_cast<int>(mix_format_->nChannels);
  frame_bytes_ = static_cast<int>(mix_format_->nBlockAlign);
  ring_ = std::make_unique<RingBuffer>(
      static_cast<std::size_t>(format_.sample_rate) * 2,
      format_.channel_count);

  int16_device_ = mix_kind == MixFormatKind::kInt16;
  if (int16_device_) {
    const std::size_t samples =
        static_cast<std::size_t>(buffer_frames_) *
        static_cast<std::size_t>(format_.channel_count);
    read_scratch_.assign(samples, 0.0f);
    write_scratch_.assign(samples, 0);
  } else {
    read_scratch_.clear();
    write_scratch_.clear();
  }
  return true;
}

bool WasapiOutput::ActivateClient() {
  client_.Reset();
  mix_format_ = nullptr;
  const HRESULT hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL,
                                       nullptr, &client_);
  if (FAILED(hr)) {
    return false;
  }
  return SUCCEEDED(client_->GetMixFormat(&mix_format_)) && mix_format_ != nullptr;
}

void WasapiOutput::Close() {
  Stop();

  if (client_) {
    client_->Reset();
  }
  ring_.reset();
  render_.Reset();
  client_.Reset();
  device_.Reset();
  enumerator_.Reset();

  if (mix_format_ != nullptr) {
    CoTaskMemFree(mix_format_);
    mix_format_ = nullptr;
  }
  if (event_ != nullptr) {
    CloseHandle(event_);
    event_ = nullptr;
  }
  if (com_initialized_) {
    CoUninitialize();
    com_initialized_ = false;
  }
  format_ = OutputFormat{};
  buffer_frames_ = 0;
  frame_bytes_ = 0;
  int16_device_ = false;
  read_scratch_.clear();
  write_scratch_.clear();
  device_lost_.store(false);
}

void WasapiOutput::Flush() {
  const bool was_running = running_.load();
  Stop();
  if (client_) {
    client_->Reset();
  }
  if (ring_) {
    ring_->Clear();
  }
  if (was_running) {
    Start();
  }
}

bool WasapiOutput::Start() {
  if (!client_ || !render_ || !ring_ || running_.load() ||
      device_lost_.load()) {
    return false;
  }
  if (FAILED(client_->Start())) {
    return false;
  }
  running_.store(true);
  thread_ = std::thread(&WasapiOutput::Run, this);
  return true;
}

void WasapiOutput::Stop() {
  running_.store(false);
  if (event_ != nullptr) {
    SetEvent(event_);
  }
  if (thread_.joinable()) {
    thread_.join();
  }
  // Keep the device buffer intact so a paused stream can resume without
  // dropping the audio already queued in the driver. Close() resets it.
  if (client_) {
    client_->Stop();
  }
}

std::size_t WasapiOutput::Write(const float* interleaved,
                                std::size_t frame_count) {
  if (!ring_ || !running_.load() || device_lost_.load()) {
    return 0;
  }
  return ring_->Write(interleaved, frame_count);
}

void WasapiOutput::Run() {
  const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool uninitialize = SUCCEEDED(com);

  DWORD task_index = 0;
  HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);

  while (running_.load()) {
    const DWORD wait = WaitForSingleObject(event_, 200);
    if (!running_.load()) {
      break;
    }
    if (wait != WAIT_OBJECT_0) {
      continue;
    }

    UINT32 padding = 0;
    if (FAILED(client_->GetCurrentPadding(&padding))) {
      device_lost_.store(true);
      break;
    }
    if (padding >= buffer_frames_) {
      continue;
    }

    const UINT32 available = buffer_frames_ - padding;
    BYTE* buffer = nullptr;
    if (FAILED(render_->GetBuffer(available, &buffer))) {
      device_lost_.store(true);
      break;
    }

    std::size_t got = 0;
    if (int16_device_) {
      got = ring_->Read(read_scratch_.data(),
                        static_cast<std::size_t>(available));
      const std::size_t channels =
          static_cast<std::size_t>(format_.channel_count);
      const std::size_t filled = got * channels;
      const std::size_t total = static_cast<std::size_t>(available) * channels;
      for (std::size_t i = 0; i < total; ++i) {
        write_scratch_[i] =
            FloatToInt16(i < filled ? read_scratch_[i] : 0.0f);
      }
      std::memcpy(buffer, write_scratch_.data(),
                  static_cast<std::size_t>(available) *
                      static_cast<std::size_t>(frame_bytes_));
      if (got < available) {
        underruns_.fetch_add(1);
      }
    } else {
      got = ring_->Read(reinterpret_cast<float*>(buffer),
                        static_cast<std::size_t>(available));
      if (got < available) {
        std::memset(buffer + got * static_cast<std::size_t>(frame_bytes_), 0,
                    (available - got) * static_cast<std::size_t>(frame_bytes_));
        underruns_.fetch_add(1);
      }
    }
    render_->ReleaseBuffer(available, 0);
    frames_played_.fetch_add(got);
  }

  if (task != nullptr) {
    AvRevertMmThreadCharacteristics(task);
  }
  if (uninitialize) {
    CoUninitialize();
  }
}

}  // namespace nope::music

#endif  // _WIN32
