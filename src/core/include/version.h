#pragma once

#define NOPE_MUSIC_VERSION_MAJOR 0
#define NOPE_MUSIC_VERSION_MINOR 1
#define NOPE_MUSIC_VERSION_PATCH 0
#define NOPE_MUSIC_VERSION_STRING "0.1.0"

#define NOPE_MUSIC_ABI_VERSION 4

#ifdef __cplusplus
extern "C" {
#endif

int nope_music_abi_version(void);
const char* nope_music_version_string(void);

#ifdef __cplusplus
}
#endif
