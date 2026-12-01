#pragma once

#ifdef _WIN32

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "audio/output.h"
#include "audio/ring_buffer.h"

namespace nope::music {

// WASAPI shared-mode output. The device thread only moves frames from the ring
// buffer into the render client: no locks, allocations or logging there.
class WasapiOutput final : public AudioOutput {
 public:
  WasapiOutput() = default;
  ~WasapiOutput() override;

  WasapiOutput(const WasapiOutput&) = delete;
  WasapiOutput& operator=(const WasapiOutput&) = delete;

  bool Open(const OutputFormat& format) override;
  void Close() override;
  bool Start() override;
  void Stop() override;
  void Flush() override;
  std::size_t Write(const float* interleaved, std::size_t frame_count) override;

  // Pins the endpoint by its stable id. Empty (the default) follows the
  // system default render device; a device that no longer exists falls back to
  // the default endpoint instead of failing the whole output.
  void set_device_id(std::string id) { device_id_ = std::move(id); }
  const std::string& device_id() const { return device_id_; }

  OutputFormat format() const override { return format_; }
  std::uint64_t frames_played() const override { return frames_played_.load(); }
  std::uint64_t underrun_count() const override { return underruns_.load(); }
  bool device_lost() const override { return device_lost_.load(); }
  bool is_device() const override { return true; }

 private:
  bool ActivateClient();
  void Run();

  Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator_;
  Microsoft::WRL::ComPtr<IMMDevice> device_;
  Microsoft::WRL::ComPtr<IAudioClient> client_;
  Microsoft::WRL::ComPtr<IAudioRenderClient> render_;
  WAVEFORMATEX* mix_format_ = nullptr;
  HANDLE event_ = nullptr;
  UINT32 buffer_frames_ = 0;
  int frame_bytes_ = 0;
  int bytes_per_sample_ = 0;
  bool float_device_ = false;
  std::vector<float> read_scratch_;
  std::vector<std::uint8_t> write_scratch_;
  bool com_initialized_ = false;
  std::string device_id_;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::unique_ptr<RingBuffer> ring_;
  OutputFormat format_;
  std::atomic<std::uint64_t> frames_played_{0};
  std::atomic<std::uint64_t> underruns_{0};
  std::atomic<bool> device_lost_{false};
};

}  // namespace nope::music

#endif  // _WIN32
