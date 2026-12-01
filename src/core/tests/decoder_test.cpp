#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <atomic>

#include "audio/audio_decoder.h"
#include "log.h"
#include "test_support.h"

namespace {

std::atomic<int> g_log_count{0};

void CountLog(int, const char*, void*) {
  g_log_count.fetch_add(1);
}

}  // namespace

namespace fs = std::filesystem;

#ifndef NOPE_FIXTURE_DIR
#define NOPE_FIXTURE_DIR ""
#endif

namespace {

std::string ToUtf8(const fs::path& path) {
  const std::u8string value = path.u8string();
  return std::string(reinterpret_cast<const char*>(value.data()),
                     value.size());
}

fs::path FixturePath(const std::string& name) {
  return fs::path(
             std::u8string(reinterpret_cast<const char8_t*>(NOPE_FIXTURE_DIR))) /
         name;
}

fs::path UniquePath(const char* name) {
  const auto stamp = std::chrono::duration_cast<std::chrono::microseconds>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
  std::error_code error;
  return fs::temp_directory_path(error) /
         (std::string("nope-decoder-") + std::to_string(stamp) + "-" + name);
}

void WriteBytes(const fs::path& path, const std::vector<char>& bytes) {
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

NOPE_TEST(null_arguments_rejected) {
  nope::music::AudioDecoder decoder;
  NOPE_CHECK_EQ(decoder.DecodeFile(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
}

NOPE_TEST(missing_file_returns_io_error) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  const nopemusic_status status =
      decoder.DecodeFile("this-file-does-not-exist.nope", &audio);
  NOPE_CHECK_EQ(status, NOPEMUSIC_ERROR_IO);
  NOPE_CHECK(!decoder.LastError().empty());
}

NOPE_TEST(decoder_is_reusable_after_failure) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;

  NOPE_CHECK_EQ(decoder.DecodeFile("missing.nope", &audio),
                NOPEMUSIC_ERROR_IO);
  NOPE_CHECK_EQ(decoder.DecodeFile("also-missing.nope", &audio),
                NOPEMUSIC_ERROR_IO);
  NOPE_CHECK(!decoder.LastError().empty());
}

NOPE_TEST(streams_until_end_of_file) {
  const std::string path = ToUtf8(FixturePath("sine_1s.wav"));
  nope::music::AudioDecoder decoder;
  nope::music::AudioInfo info;
  NOPE_CHECK_EQ(decoder.Open(path.c_str(), &info), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(info.sample_rate, 44100);
  NOPE_CHECK_EQ(info.channel_count, 2);
  NOPE_CHECK(info.duration_ms >= 900);

  std::vector<float> buffer(
      4096 * static_cast<std::size_t>(info.channel_count), 0.0f);
  std::size_t total_frames = 0;
  while (true) {
    std::size_t frames = 0;
    NOPE_CHECK_EQ(decoder.Read(buffer.data(), 4096, &frames), NOPEMUSIC_OK);
    if (frames == 0) {
      break;
    }
    total_frames += frames;
  }
  decoder.Close();

  NOPE_CHECK(total_frames > 43000);
  NOPE_CHECK(total_frames < 45100);
}

NOPE_TEST(m4a_trims_priming_and_padding) {
  const std::string path = ToUtf8(FixturePath("sine_1s.m4a"));
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  NOPE_CHECK_EQ(decoder.DecodeFile(path.c_str(), &audio), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(audio.sample_rate, 44100);
  NOPE_CHECK_EQ(audio.channel_count, 2);
  NOPE_CHECK_EQ(audio.duration_ms, 1000);

  const std::size_t frames =
      audio.samples.size() / static_cast<std::size_t>(audio.channel_count);
  const std::size_t expected = static_cast<std::size_t>(
      audio.duration_ms * audio.sample_rate / 1000);
  NOPE_CHECK_EQ(expected, std::size_t{44100});
  NOPE_CHECK_EQ(frames, expected);
}

NOPE_TEST(decodes_metadata_and_samples) {
  const std::string path = ToUtf8(FixturePath("sine_1s.flac"));
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  NOPE_CHECK_EQ(decoder.DecodeFile(path.c_str(), &audio), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(audio.sample_rate, 44100);
  NOPE_CHECK_EQ(audio.channel_count, 2);
  NOPE_CHECK_EQ(audio.codec_name, std::string("flac"));
  NOPE_CHECK(!audio.samples.empty());
}

NOPE_TEST(zero_length_file_returns_error) {
  const fs::path path = UniquePath("empty.wav");
  WriteBytes(path, {});
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  NOPE_CHECK(decoder.DecodeFile(ToUtf8(path).c_str(), &audio) != NOPEMUSIC_OK);
  std::error_code error;
  fs::remove(path, error);
}

NOPE_TEST(text_file_returns_error) {
  const fs::path path = UniquePath("fake.mp3");
  WriteBytes(path, std::vector<char>(1024, 'x'));
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  NOPE_CHECK(decoder.DecodeFile(ToUtf8(path).c_str(), &audio) != NOPEMUSIC_OK);
  std::error_code error;
  fs::remove(path, error);
}

NOPE_TEST(seek_lands_on_the_target_sample) {
  const std::string path = ToUtf8(FixturePath("sine_1s.wav"));
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio full;
  NOPE_CHECK_EQ(decoder.DecodeFile(path.c_str(), &full), NOPEMUSIC_OK);

  nope::music::AudioInfo info;
  NOPE_CHECK_EQ(decoder.Open(path.c_str(), &info), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(decoder.Seek(500), NOPEMUSIC_OK);

  std::vector<float> buffer(
      256 * static_cast<std::size_t>(info.channel_count), 0.0f);
  std::size_t frames = 0;
  NOPE_CHECK_EQ(decoder.Read(buffer.data(), 256, &frames), NOPEMUSIC_OK);
  decoder.Close();
  NOPE_CHECK(frames > 0);

  const std::size_t offset =
      static_cast<std::size_t>(500 * info.sample_rate / 1000) *
      static_cast<std::size_t>(info.channel_count);
  NOPE_CHECK(offset + buffer.size() <= full.samples.size());
  bool matched = true;
  for (std::size_t i = 0; matched && i < buffer.size(); ++i) {
    matched = std::fabs(buffer[i] - full.samples[offset + i]) < 1e-3f;
  }
  NOPE_CHECK(matched);
}

NOPE_TEST(seek_clamps_out_of_range) {
  const std::string path = ToUtf8(FixturePath("sine_1s.wav"));
  nope::music::AudioDecoder decoder;
  nope::music::AudioInfo info;
  NOPE_CHECK_EQ(decoder.Open(path.c_str(), &info), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(decoder.Seek(-100), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(decoder.Seek(1000000), NOPEMUSIC_OK);
  decoder.Close();
}

NOPE_TEST(seek_to_zero_matches_the_start) {
  const std::string path = ToUtf8(FixturePath("sine_1s.wav"));
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio full;
  NOPE_CHECK_EQ(decoder.DecodeFile(path.c_str(), &full), NOPEMUSIC_OK);

  nope::music::AudioInfo info;
  NOPE_CHECK_EQ(decoder.Open(path.c_str(), &info), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(decoder.Seek(0), NOPEMUSIC_OK);

  std::vector<float> buffer(
      128 * static_cast<std::size_t>(info.channel_count), 0.0f);
  std::size_t frames = 0;
  NOPE_CHECK_EQ(decoder.Read(buffer.data(), 128, &frames), NOPEMUSIC_OK);
  decoder.Close();

  NOPE_CHECK(frames > 0);
  bool matched = true;
  for (std::size_t i = 0; matched && i < buffer.size(); ++i) {
    matched = std::fabs(buffer[i] - full.samples[i]) < 1e-3f;
  }
  NOPE_CHECK(matched);
}

NOPE_TEST(read_with_zero_capacity_is_a_noop) {
  const std::string path = ToUtf8(FixturePath("sine_1s.wav"));
  nope::music::AudioDecoder decoder;
  nope::music::AudioInfo info;
  NOPE_CHECK_EQ(decoder.Open(path.c_str(), &info), NOPEMUSIC_OK);

  std::size_t frames = 123;
  NOPE_CHECK_EQ(decoder.Read(nullptr, 0, &frames), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(frames, std::size_t{0});

  std::vector<float> buffer(
      64 * static_cast<std::size_t>(info.channel_count), 0.0f);
  NOPE_CHECK_EQ(decoder.Read(buffer.data(), 64, &frames), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(frames, std::size_t{64});
  decoder.Close();
}

NOPE_TEST(finalize_is_idempotent) {
  const std::string path = ToUtf8(FixturePath("sine_1s.flac"));
  nope::music::AudioDecoder decoder;
  nope::music::AudioInfo info;
  NOPE_CHECK_EQ(decoder.Open(path.c_str(), &info), NOPEMUSIC_OK);

  std::vector<float> buffer(
      4096 * static_cast<std::size_t>(info.channel_count), 0.0f);
  while (true) {
    std::size_t frames = 0;
    NOPE_CHECK_EQ(decoder.Read(buffer.data(), 4096, &frames), NOPEMUSIC_OK);
    if (frames == 0) {
      break;
    }
  }
  NOPE_CHECK_EQ(decoder.Finalize(), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(decoder.Finalize(), NOPEMUSIC_OK);
  decoder.Close();
}

NOPE_TEST(truncated_file_does_not_crash) {
  const fs::path source = FixturePath("sine_1s.mp3");
  std::ifstream stream(source, std::ios::binary);
  NOPE_CHECK(stream.good());
  std::vector<char> bytes(2048);
  stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  bytes.resize(static_cast<std::size_t>(stream.gcount()));

  const fs::path path = UniquePath("truncated.mp3");
  WriteBytes(path, bytes);
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  const nopemusic_status status = decoder.DecodeFile(ToUtf8(path).c_str(), &audio);
  NOPE_CHECK(status == NOPEMUSIC_OK || status == NOPEMUSIC_ERROR_IO);

  std::error_code error;
  fs::remove(path, error);
}

NOPE_TEST(reports_decode_errors_to_the_log) {
  NOPE_CHECK_EQ(nopemusic_set_log_callback(&CountLog, nullptr), NOPEMUSIC_OK);
  g_log_count.store(0);

  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  NOPE_CHECK_EQ(decoder.DecodeFile("missing-for-log.nope", &audio),
                NOPEMUSIC_ERROR_IO);
  NOPE_CHECK(g_log_count.load() > 0);

  NOPE_CHECK_EQ(nopemusic_set_log_callback(nullptr, nullptr), NOPEMUSIC_OK);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "decoder_test");
}
