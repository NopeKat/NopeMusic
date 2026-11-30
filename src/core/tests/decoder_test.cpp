#include "audio/audio_decoder.h"

#include "test_support.h"

NOPE_TEST(null_arguments_rejected) {
  nope::music::AudioDecoder decoder;
  NOPE_CHECK_EQ(decoder.DecodeFile(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
}

NOPE_TEST(missing_file_returns_io_error) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  const nope_music_status status =
      decoder.DecodeFile("this-file-does-not-exist.nope", &audio);
  NOPE_CHECK_EQ(status, NOPE_MUSIC_ERROR_IO);
  NOPE_CHECK(!decoder.LastError().empty());
}

NOPE_TEST(decoder_is_reusable_after_failure) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;

  NOPE_CHECK_EQ(decoder.DecodeFile("missing.nope", &audio),
                NOPE_MUSIC_ERROR_IO);
  NOPE_CHECK_EQ(decoder.DecodeFile("also-missing.nope", &audio),
                NOPE_MUSIC_ERROR_IO);
  NOPE_CHECK(!decoder.LastError().empty());
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "decoder_test");
}
