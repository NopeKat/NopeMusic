#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef NOPEMUSIC_WITH_FFMPEG
#include "audio/audio_decoder.h"
#endif

#include "library.h"
#include "player.h"
#include "status.h"
#include "util/sha256.h"
#include "version.h"

namespace {

void print_usage() {
  std::printf("nope_probe %s\n", NOPEMUSIC_VERSION_STRING);
  std::printf("usage: nope_probe <command> [file]\n");
  std::printf("  version          print ABI and version\n");
  std::printf("  smoke            run a state-machine smoke check\n");
  std::printf("  --scan <db> <dir>  scan a directory into a media library\n");
#ifdef NOPEMUSIC_WITH_FFMPEG
  std::printf("  --info <file>    print codec, sample rate, channels, duration\n");
  std::printf("  --pcm <file>     print the SHA-256 of decoded float32 PCM\n");
  std::printf("  --lyrics <file>  print embedded lyrics\n");
  std::printf("  --play <file>    play a file and report device and underruns\n");
#endif
}

#ifdef NOPEMUSIC_WITH_FFMPEG
int run_info(const char* path) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  const nopemusic_status status = decoder.DecodeFile(path, &audio);
  if (status != NOPEMUSIC_OK) {
    std::fprintf(stderr, "info: %s (%s)\n",
                 nopemusic_status_message(status), decoder.LastError().c_str());
    return 1;
  }

  std::printf("codec: %s\n", audio.codec_name.c_str());
  std::printf("sample_rate: %d\n", audio.sample_rate);
  std::printf("channels: %d\n", audio.channel_count);
  std::printf("duration_ms: %lld\n",
              static_cast<long long>(audio.duration_ms));
  std::printf("samples: %zu\n", audio.samples.size());
  return 0;
}

int run_pcm(const char* path) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  const nopemusic_status status = decoder.DecodeFile(path, &audio);
  if (status != NOPEMUSIC_OK) {
    std::fprintf(stderr, "pcm: %s (%s)\n", nopemusic_status_message(status),
                 decoder.LastError().c_str());
    return 1;
  }

  if (audio.samples.empty()) {
    std::fprintf(stderr, "pcm: decoded audio is empty\n");
    return 1;
  }

  const std::string digest =
      nope::music::Sha256Hex(audio.samples.data(),
                             audio.samples.size() * sizeof(float));

  std::printf("sha256: %s\n", digest.c_str());
  std::printf("sample_rate: %d\n", audio.sample_rate);
  std::printf("channels: %d\n", audio.channel_count);
  std::printf("samples: %zu\n", audio.samples.size());
  return 0;
}

int run_lyrics(const char* path) {
  uint32_t length = 0;
  nopemusic_status status = nopemusic_track_lyrics(path, nullptr, 0, &length);
  if (status != NOPEMUSIC_OK) {
    std::fprintf(stderr, "lyrics: %s\n", nopemusic_status_message(status));
    return 1;
  }
  if (length == 0) {
    std::printf("lyrics: (empty)\n");
    return 0;
  }

  std::vector<char> buffer(static_cast<std::size_t>(length) + 1, '\0');
  status = nopemusic_track_lyrics(path, buffer.data(), length + 1, &length);
  if (status != NOPEMUSIC_OK) {
    std::fprintf(stderr, "lyrics: %s\n", nopemusic_status_message(status));
    return 1;
  }
  std::printf("%s\n", buffer.data());
  return 0;
}

int run_play(const char* path) {
  nope::music::AudioDecoder decoder;
  nope::music::AudioInfo info;
  const nopemusic_status opened = decoder.Open(path, &info);
  if (opened != NOPEMUSIC_OK) {
    std::fprintf(stderr, "play: %s (%s)\n",
                 nopemusic_status_message(opened), decoder.LastError().c_str());
    return 1;
  }
  decoder.Close();

  nopemusic_player* player = nopemusic_player_open();
  if (player == nullptr) {
    std::fprintf(stderr, "play: open failed\n");
    return 1;
  }

  nopemusic_status status = nopemusic_player_set_source(player, path);
  if (status == NOPEMUSIC_OK) {
    status = nopemusic_player_play(player);
  }

  int has_device = 0;
  if (status == NOPEMUSIC_OK) {
    nopemusic_player_has_device(player, &has_device);
    std::printf("device: %s\n", has_device != 0 ? "wasapi" : "null");
    const auto duration =
        std::chrono::milliseconds(info.duration_ms > 0 ? info.duration_ms : 1000);
    std::this_thread::sleep_for(duration + std::chrono::milliseconds(200));
  }

  uint64_t underruns = 0;
  nopemusic_player_underrun_count(player, &underruns);
  if (status == NOPEMUSIC_OK) {
    std::printf("underruns: %llu\n",
                static_cast<unsigned long long>(underruns));
    status = nopemusic_player_stop(player);
  } else {
    std::fprintf(stderr, "play: %s\n", nopemusic_status_message(status));
  }

  nopemusic_player_close(player);
  return status == NOPEMUSIC_OK ? 0 : 1;
}
#endif

int run_scan(const char* database_path, const char* root_path) {
  nopemusic_library* library = nullptr;
  nopemusic_status status =
      nopemusic_library_open(database_path, &library);
  if (status != NOPEMUSIC_OK) {
    std::fprintf(stderr, "scan: %s\n", nopemusic_status_message(status));
    return 1;
  }

  const auto started = std::chrono::steady_clock::now();
  nopemusic_scan_result result{};
  status = nopemusic_library_scan(library, root_path, &result);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - started)
                           .count();

  uint64_t tracks = 0;
  if (status == NOPEMUSIC_OK) {
    nopemusic_library_track_count(library, &tracks);
  }
  nopemusic_library_close(library);

  if (status != NOPEMUSIC_OK) {
    std::fprintf(stderr, "scan: %s\n", nopemusic_status_message(status));
    return 1;
  }

  std::printf("added: %llu\n", static_cast<unsigned long long>(result.added));
  std::printf("updated: %llu\n",
              static_cast<unsigned long long>(result.updated));
  std::printf("skipped: %llu\n",
              static_cast<unsigned long long>(result.skipped));
  std::printf("missing: %llu\n",
              static_cast<unsigned long long>(result.missing));
  std::printf("tracks: %llu\n", static_cast<unsigned long long>(tracks));
  std::printf("elapsed_ms: %lld\n", static_cast<long long>(elapsed));
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 1;
  }

  if (std::strcmp(argv[1], "version") == 0) {
    std::printf("version: %s\n", NOPEMUSIC_VERSION_STRING);
    std::printf("abi: %s\n", nopemusic_abi_version_string());
    return 0;
  }

  if (std::strcmp(argv[1], "smoke") == 0) {
    nopemusic_player* player = nopemusic_player_open();
    if (player == nullptr) {
      std::printf("smoke: open failed\n");
      return 1;
    }
    nopemusic_status status = nopemusic_player_play(player);
    bool ok = status == NOPEMUSIC_OK &&
              nopemusic_player_state(player) == NOPEMUSIC_PLAYBACK_PLAYING;
    nopemusic_player_close(player);
    std::printf("smoke: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
  }

  if (std::strcmp(argv[1], "--scan") == 0 && argc == 4) {
    return run_scan(argv[2], argv[3]);
  }

#ifdef NOPEMUSIC_WITH_FFMPEG
  if (std::strcmp(argv[1], "--info") == 0 && argc == 3) {
    return run_info(argv[2]);
  }
  if (std::strcmp(argv[1], "--pcm") == 0 && argc == 3) {
    return run_pcm(argv[2]);
  }
  if (std::strcmp(argv[1], "--lyrics") == 0 && argc == 3) {
    return run_lyrics(argv[2]);
  }
  if (std::strcmp(argv[1], "--play") == 0 && argc == 3) {
    return run_play(argv[2]);
  }
#endif

  print_usage();
  return 1;
}
