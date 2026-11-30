#pragma once

// Application version: x.y.z.n
// x.y.z follows semantic versioning; n is the release channel:
// 0 nightly / 1 alpha / 2 beta / 3 stable / 4 lts.
// All four segments are currently reset to 0.
#define NOPEMUSIC_VERSION_MAJOR 0
#define NOPEMUSIC_VERSION_MINOR 0
#define NOPEMUSIC_VERSION_PATCH 0
#define NOPEMUSIC_VERSION_CHANNEL 0
#define NOPEMUSIC_VERSION_STRING "0.0.0.0"

// ABI version: x.y.z.n
// The first three segments track the application version this ABI ships with.
// The fourth segment is the ABI iteration counter, NOT a release channel.
// Increment the iteration whenever the ABI changes (added interface, changed
// struct layout or semantics). All four segments are currently reset to 0.
#define NOPEMUSIC_ABI_VERSION_MAJOR 0
#define NOPEMUSIC_ABI_VERSION_MINOR 0
#define NOPEMUSIC_ABI_VERSION_PATCH 0
#define NOPEMUSIC_ABI_VERSION_ITERATION 0
#define NOPEMUSIC_ABI_VERSION_STRING "0.0.0.0"

// Plugin version: x.y.z.n
// Reserved ahead of the P2 plugin system. The first three segments track the
// application version; the fourth is the plugin iteration counter. The plugin
// interface and compatibility rules are defined when the system is enabled.
#define NOPEMUSIC_PLUGIN_VERSION_MAJOR 0
#define NOPEMUSIC_PLUGIN_VERSION_MINOR 0
#define NOPEMUSIC_PLUGIN_VERSION_PATCH 0
#define NOPEMUSIC_PLUGIN_VERSION_ITERATION 0
#define NOPEMUSIC_PLUGIN_VERSION_STRING "0.0.0.0"

#ifdef __cplusplus
extern "C" {
#endif

// Returns the fourth ABI segment (iteration counter), kept for compatibility
// with existing callers. Use nopemusic_abi_version_string for full validation.
int nopemusic_abi_version(void);
const char* nopemusic_abi_version_string(void);
const char* nopemusic_version_string(void);

#ifdef __cplusplus
}
#endif
