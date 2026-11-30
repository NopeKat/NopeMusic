#pragma once

#include <string>

namespace nope::music {

// Canonical path used as the media library key: absolute, '/'-separated and
// lowercased on case-insensitive platforms. All other modules use this form.
std::string NormalizePathKey(const std::string& utf8_path);

}  // namespace nope::music
