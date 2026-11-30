#pragma once

// Application version: x.y.z.n
// x.y.z follows semantic versioning; n is the iteration counter, not a
// release channel. Channels are a release property and are not encoded here.
// All four segments are currently reset to 0.
#define NOPEMUSIC_VERSION_MAJOR 0
#define NOPEMUSIC_VERSION_MINOR 0
#define NOPEMUSIC_VERSION_PATCH 0
#define NOPEMUSIC_VERSION_ITERATION 0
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
