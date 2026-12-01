#pragma once

#include <string>
#include <vector>

namespace nope::music {

// One render endpoint as reported by the platform. The id is the stable
// endpoint string, which is what the player takes to pin an output device;
// the name is for display only.
struct AudioDeviceInfo {
  std::string id;
  std::string name;
  bool is_default = false;
};

// Empty when the platform has no enumeration API or no active endpoints.
std::vector<AudioDeviceInfo> EnumerateAudioOutputDevices();

}  // namespace nope::music
