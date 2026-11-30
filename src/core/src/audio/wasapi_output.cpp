#include "audio/wasapi_output.h"

#ifdef _WIN32

#include <avrt.h>
#include <ksmedia.h>
#include <mmreg.h>

#include <algorithm>
#include <cstring>

namespace nope::music {

namespace {

// 200 ms device buffer keeps latency low while leaving room for scheduling.
constexpr REFERENCE_TIME kBufferDuration100Ns = 2000000;

// The ring buffer stores float32, so only IEEE float mix formats are usable.
bool IsFloatMixFormat(const WAVEFORMATEX* format) {
  if (format == nullptr) {
    return false;
  }
  if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
    return true;
  }
  if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
      format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
    const auto* extended =
        reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
    return IsEqualGUID(extended->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) !=
           0;
  }
  return false;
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

  if (!ActivateClient() || !IsFloatMixFormat(mix_format_)) {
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
  device_lost_.store(false);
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

    const std::size_t got = ring_->Read(
        reinterpret_cast<float*>(buffer), static_cast<std::size_t>(available));
    if (got < available) {
      std::memset(buffer + got * static_cast<std::size_t>(frame_bytes_), 0,
                  (available - got) * static_cast<std::size_t>(frame_bytes_));
      underruns_.fetch_add(1);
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
