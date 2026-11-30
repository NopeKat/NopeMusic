#include <cstring>
#include <string>

#include "test_support.h"
#include "util/sha256.h"

namespace {

const char* kEmptyDigest =
    "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
const char* kAbcDigest =
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const char* kTwoBlockDigest =
    "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1";
const char* kMillionADigest =
    "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";

}  // namespace

NOPE_TEST(empty_input) {
  NOPE_CHECK_EQ(nope::music::Sha256Hex("", 0), std::string(kEmptyDigest));
}

NOPE_TEST(abc_vector) {
  const char input[] = "abc";
  NOPE_CHECK_EQ(nope::music::Sha256Hex(input, 3), std::string(kAbcDigest));
}

NOPE_TEST(two_block_vector) {
  const char input[] =
      "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  NOPE_CHECK_EQ(nope::music::Sha256Hex(input, std::strlen(input)),
                std::string(kTwoBlockDigest));
}

NOPE_TEST(incremental_matches_single_shot) {
  const std::string input(1000, 'x');
  const std::string expected = nope::music::Sha256Hex(input.data(), input.size());

  nope::music::Sha256 hash;
  std::size_t offset = 0;
  std::size_t chunk = 7;
  while (offset < input.size()) {
    const std::size_t take =
        input.size() - offset < chunk ? input.size() - offset : chunk;
    hash.Update(input.data() + offset, take);
    offset += take;
    chunk = chunk % 31 + 1;
  }
  NOPE_CHECK_EQ(hash.HexDigest(), expected);
}

NOPE_TEST(million_a_vector) {
  const std::string input(1000000, 'a');
  NOPE_CHECK_EQ(nope::music::Sha256Hex(input.data(), input.size()),
                std::string(kMillionADigest));
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "sha256_test");
}
