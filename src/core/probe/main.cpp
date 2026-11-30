#include <cstdio>
#include <cstring>

#include "player.h"
#include "status.h"
#include "version.h"

namespace {

void print_usage() {
  std::printf("nope_probe %s\n", NOPE_MUSIC_VERSION_STRING);
  std::printf("usage: nope_probe <command>\n");
  std::printf("  version   print ABI and version\n");
  std::printf("  smoke     run a state-machine smoke check\n");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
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

  print_usage();
  return 1;
}
