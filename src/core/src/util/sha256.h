#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace nope::music {

// Plain C++ SHA-256 so PCM digests can be produced on every platform without
// depending on OS crypto APIs or third-party libraries.
class Sha256 {
 public:
  Sha256();

  void Update(const void* data, std::size_t size);

  // Finalizes the digest and returns it as lowercase hex. Idempotent: repeated
  // calls return the same value once finalized.
  std::string HexDigest();

 private:
  void Transform(const std::uint8_t* block);

  std::uint32_t state_[8];
  std::uint8_t buffer_[64];
  std::size_t buffer_size_;
  std::uint64_t total_bytes_;
  std::string digest_;
  bool finalized_;
};

std::string Sha256Hex(const void* data, std::size_t size);

}  // namespace nope::music
