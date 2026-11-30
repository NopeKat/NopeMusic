#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifdef NOPE_MUSIC_WITH_FFMPEG
#include "audio/audio_decoder.h"
#endif

#include "player.h"
#include "status.h"
#include "version.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

namespace {

void print_usage() {
  std::printf("nope_probe %s\n", NOPE_MUSIC_VERSION_STRING);
  std::printf("usage: nope_probe <command> [file]\n");
  std::printf("  version          print ABI and version\n");
  std::printf("  smoke            run a state-machine smoke check\n");
#ifdef NOPE_MUSIC_WITH_FFMPEG
  std::printf("  --info <file>    print codec, sample rate, channels, duration\n");
  std::printf("  --pcm <file>     print the SHA-256 of decoded float32 PCM\n");
#endif
}

bool sha256_of_bytes(const void* data, std::size_t size, std::string* digest) {
#ifdef _WIN32
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                  0) != 0) {
    return false;
  }

  DWORD hash_size = 0;
  DWORD query_size = 0;
  bool ok = false;
  do {
    if (BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH,
                          reinterpret_cast<PUCHAR>(&hash_size),
                          sizeof(hash_size), &query_size, 0) != 0) {
      break;
    }

    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
      break;
    }

    ok = BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)),
                        static_cast<ULONG>(size), 0) == 0;
    if (ok) {
      std::vector<unsigned char> bytes(hash_size);
      ok = BCryptFinishHash(hash, bytes.data(), hash_size, 0) == 0;
      if (ok) {
        static const char kHex[] = "0123456789abcdef";
        digest->clear();
        digest->reserve(bytes.size() * 2);
        for (unsigned char byte : bytes) {
          digest->push_back(kHex[byte >> 4]);
          digest->push_back(kHex[byte & 0x0F]);
        }
      }
    }

    BCryptDestroyHash(hash);
  } while (false);

  BCryptCloseAlgorithmProvider(algorithm, 0);
  return ok;
#else
  (void)data;
  (void)size;
  (void)digest;
  return false;
#endif
}

#ifdef NOPE_MUSIC_WITH_FFMPEG
int run_info(const char* path) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  const nope_music_status status = decoder.DecodeFile(path, &audio);
  if (status != NOPE_MUSIC_OK) {
    std::fprintf(stderr, "info: %s (%s)\n",
                 nope_music_status_message(status), decoder.LastError().c_str());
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
  const nope_music_status status = decoder.DecodeFile(path, &audio);
  if (status != NOPE_MUSIC_OK) {
    std::fprintf(stderr, "pcm: %s (%s)\n", nope_music_status_message(status),
                 decoder.LastError().c_str());
    return 1;
  }

  if (audio.samples.empty()) {
    std::fprintf(stderr, "pcm: decoded audio is empty\n");
    return 1;
  }

  std::string digest;
  if (!sha256_of_bytes(audio.samples.data(),
                       audio.samples.size() * sizeof(float), &digest)) {
    std::fprintf(stderr, "pcm: sha256 computation failed\n");
    return 1;
  }

  std::printf("sha256: %s\n", digest.c_str());
  std::printf("sample_rate: %d\n", audio.sample_rate);
  std::printf("channels: %d\n", audio.channel_count);
  std::printf("samples: %zu\n", audio.samples.size());
  return 0;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 1;
  }

  if (std::strcmp(argv[1], "version") == 0) {
    std::printf("version: %s\n", NOPE_MUSIC_VERSION_STRING);
    std::printf("abi: %d\n", nope_music_abi_version());
    return 0;
  }

  if (std::strcmp(argv[1], "smoke") == 0) {
    nope_music_player* player = nope_music_player_open();
    if (player == nullptr) {
      std::printf("smoke: open failed\n");
      return 1;
    }
    nope_music_status status = nope_music_player_play(player);
    bool ok = status == NOPE_MUSIC_OK &&
              nope_music_player_state(player) == NOPE_MUSIC_PLAYBACK_PLAYING;
    nope_music_player_close(player);
    std::printf("smoke: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
  }

#ifdef NOPE_MUSIC_WITH_FFMPEG
  if (std::strcmp(argv[1], "--info") == 0 && argc == 3) {
    return run_info(argv[2]);
  }
  if (std::strcmp(argv[1], "--pcm") == 0 && argc == 3) {
    return run_pcm(argv[2]);
  }
#endif

  print_usage();
  return 1;
}
