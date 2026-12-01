#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nope::music {

struct CachedCover {
  std::string file_name;
  int width = 0;
  int height = 0;
};

// Decodes an embedded cover, writes 512 px and 128 px WebP derivatives into
// cache_dir, and reports the 512 px file name for the covers table.
bool BuildCoverCache(const std::vector<std::uint8_t>& input,
                     const std::string& cache_dir, const std::string& base_name,
                     CachedCover* out);

}  // namespace nope::music
