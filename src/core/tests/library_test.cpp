#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>

#include "library/library.h"
#include "test_support.h"

namespace fs = std::filesystem;

#ifndef NOPE_FIXTURE_DIR
#define NOPE_FIXTURE_DIR ""
#endif

namespace {

std::string ToUtf8(const fs::path& path) {
  const std::u8string value = path.u8string();
  return std::string(reinterpret_cast<const char*>(value.data()),
                     value.size());
}

class TempDir {
 public:
  TempDir() {
    std::error_code error;
    const auto stamp = std::chrono::duration_cast<std::chrono::microseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
    path_ = fs::temp_directory_path(error) /
            ("nope-music-library-" + std::to_string(stamp));
    fs::create_directories(path_, error);
  }

  ~TempDir() {
    std::error_code error;
    fs::remove_all(path_, error);
  }

  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

bool CopyFixture(const std::string& name, const fs::path& destination) {
  std::error_code error;
  const fs::path source =
      fs::path(std::u8string(reinterpret_cast<const char8_t*>(NOPE_FIXTURE_DIR))) /
      name;
  if (!fs::is_regular_file(source, error) || error) {
    return false;
  }
  fs::copy_file(source, destination, fs::copy_options::overwrite_existing,
                error);
  return !error;
}

}  // namespace

NOPE_TEST(open_creates_empty_library) {
  TempDir temp;
  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);
  NOPE_CHECK(library != nullptr);
  NOPE_CHECK_EQ(library->TrackCount(), 0u);
}

NOPE_TEST(scan_indexes_audio_files) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "tone.wav"));
  NOPE_CHECK(CopyFixture("sine_1s.flac", root / "tone.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(totals.added, 2u);
  NOPE_CHECK_EQ(totals.updated, 0u);
  NOPE_CHECK_EQ(totals.missing, 0u);
  NOPE_CHECK_EQ(library->TrackCount(), 2u);
}

NOPE_TEST(rescan_skips_unchanged_files) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "tone.wav"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals first;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &first), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(first.added, 1u);

  nope::music::ScanTotals second;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &second), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(second.added, 0u);
  NOPE_CHECK_EQ(second.updated, 0u);
  NOPE_CHECK_EQ(second.skipped, 1u);
}

NOPE_TEST(detects_size_change) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "tone.wav"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals first;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &first), NOPEMUSIC_OK);

  {
    std::ofstream stream(root / "tone.wav", std::ios::binary | std::ios::app);
    stream.put('\0');
  }

  nope::music::ScanTotals second;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &second), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(second.updated, 1u);
  NOPE_CHECK_EQ(library->TrackCount(), 1u);
}

NOPE_TEST(flags_missing_tracks) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "tone.wav"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals first;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &first), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(library->TrackCount(), 1u);

  std::error_code error;
  fs::remove(root / "tone.wav", error);
  NOPE_CHECK(!error);

  nope::music::ScanTotals second;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &second), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(second.missing, 1u);
  NOPE_CHECK_EQ(library->TrackCount(), 0u);
}

NOPE_TEST(rejects_missing_root) {
  TempDir temp;
  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals totals;
  const fs::path missing = temp.path() / "does-not-exist";
  NOPE_CHECK_EQ(library->Scan(ToUtf8(missing).c_str(), &totals),
                NOPEMUSIC_ERROR_IO);
}

NOPE_TEST(tolerates_corrupt_audio) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  {
    std::ofstream stream(root / "broken.mp3", std::ios::binary);
    stream << "this is not an audio file";
  }

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(totals.added, 1u);
  NOPE_CHECK_EQ(library->TrackCount(), 1u);
}

NOPE_TEST(reopens_persisted_library) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "tone.wav"));

  const fs::path database = temp.path() / "library.db";
  {
    std::unique_ptr<nope::music::Library> library;
    NOPE_CHECK_EQ(
        nope::music::Library::Open(ToUtf8(database).c_str(), &library),
        NOPEMUSIC_OK);
    nope::music::ScanTotals totals;
    NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  }

  std::unique_ptr<nope::music::Library> reopened;
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &reopened),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(reopened->TrackCount(), 1u);

  std::vector<nope::music::TrackRow> rows;
  NOPE_CHECK_EQ(reopened->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{1});
  NOPE_CHECK(rows[0].path.find("tone.wav") != std::string::npos);
}

NOPE_TEST(query_tracks_paginates) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "a.wav"));
  NOPE_CHECK(CopyFixture("sine_1s.flac", root / "b.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);
  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);

  std::vector<nope::music::TrackRow> page;
  NOPE_CHECK_EQ(library->QueryTracks(0, 1, &page), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(page.size(), std::size_t{1});
  const std::string first_path = page[0].path;

  NOPE_CHECK_EQ(library->QueryTracks(1, 1, &page), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(page.size(), std::size_t{1});
  NOPE_CHECK(page[0].path != first_path);

  NOPE_CHECK_EQ(library->QueryTracks(10, 1, &page), NOPEMUSIC_OK);
  NOPE_CHECK(page.empty());

  NOPE_CHECK_EQ(library->QueryTracks(0, 0, &page), NOPEMUSIC_OK);
  NOPE_CHECK(page.empty());
}

NOPE_TEST(extracts_embedded_cover) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_cover.flac", root / "cover.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  const fs::path cache = temp.path() / "cache";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);
  library->SetCacheDir(ToUtf8(cache).c_str());

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(totals.added, 1u);

  std::vector<nope::music::TrackRow> rows;
  NOPE_CHECK_EQ(library->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{1});
  NOPE_CHECK(rows[0].cover_id != 0);
  NOPE_CHECK(!rows[0].cover_file.empty());
  const fs::path cover(
      std::u8string(reinterpret_cast<const char8_t*>(rows[0].cover_file.c_str())));
  NOPE_CHECK(fs::is_regular_file(cover));

  nope::music::ScanTotals again;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &again), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(again.skipped, 1u);
  NOPE_CHECK_EQ(again.added, 0u);
  NOPE_CHECK_EQ(library->TrackCount(), 1u);
}

NOPE_TEST(skips_cover_without_cache_dir) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_cover.flac", root / "cover.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);

  std::vector<nope::music::TrackRow> rows;
  NOPE_CHECK_EQ(library->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{1});
  NOPE_CHECK_EQ(rows[0].cover_id, std::uint64_t{0});
  NOPE_CHECK(rows[0].cover_file.empty());
}

NOPE_TEST(ignores_unknown_extensions) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "tone.wav"));
  {
    std::ofstream notes(root / "notes.txt", std::ios::binary);
    notes << "not audio";
  }

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(totals.added, 1u);
  NOPE_CHECK_EQ(library->TrackCount(), 1u);
}

NOPE_TEST(indexes_uppercase_extensions) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "LOUD.WAV"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(totals.added, 1u);
}

NOPE_TEST(dedupes_cover_art_by_content) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_cover.flac", root / "one.flac"));
  NOPE_CHECK(CopyFixture("sine_cover.flac", root / "two.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  const fs::path cache = temp.path() / "cache";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);
  library->SetCacheDir(ToUtf8(cache).c_str());

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(totals.added, 2u);

  std::vector<nope::music::TrackRow> rows;
  NOPE_CHECK_EQ(library->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{2});
  NOPE_CHECK(rows[0].cover_id != 0);
  NOPE_CHECK_EQ(rows[0].cover_id, rows[1].cover_id);
  NOPE_CHECK_EQ(rows[0].cover_file, rows[1].cover_file);
}

NOPE_TEST(revives_missing_track_with_same_stamp) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  const fs::path track = root / "tone.wav";
  NOPE_CHECK(CopyFixture("sine_1s.wav", track));

  std::error_code error;
  const auto stamp = fs::last_write_time(track, error);
  NOPE_CHECK(!error);

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals first;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &first), NOPEMUSIC_OK);

  fs::remove(track, error);
  nope::music::ScanTotals missing;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &missing), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(missing.missing, 1u);
  NOPE_CHECK_EQ(library->TrackCount(), 0u);

  NOPE_CHECK(CopyFixture("sine_1s.wav", track));
  fs::last_write_time(track, stamp, error);
  NOPE_CHECK(!error);

  nope::music::ScanTotals revived;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &revived), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(revived.updated, 1u);
  NOPE_CHECK_EQ(library->TrackCount(), 1u);
}

NOPE_TEST(scanning_a_second_root_keeps_the_first) {
  TempDir temp;
  const fs::path root_a = temp.path() / "a";
  const fs::path root_b = temp.path() / "b";
  fs::create_directories(root_a);
  fs::create_directories(root_b);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root_a / "one.wav"));
  NOPE_CHECK(CopyFixture("sine_1s.flac", root_b / "two.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  nope::music::ScanTotals first;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root_a).c_str(), &first), NOPEMUSIC_OK);

  nope::music::ScanTotals second;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root_b).c_str(), &second), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(second.missing, 0u);
  NOPE_CHECK_EQ(library->TrackCount(), 2u);

  nope::music::ScanTotals third;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root_b).c_str(), &third), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(third.missing, 0u);
  NOPE_CHECK_EQ(library->TrackCount(), 2u);
}

NOPE_TEST(reports_scan_progress) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "one.wav"));
  NOPE_CHECK(CopyFixture("sine_1s.flac", root / "two.flac"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  std::uint64_t last_count = 0;
  std::size_t calls = 0;
  library->SetScanProgressSink([&](std::uint64_t scanned, const std::string&) {
    last_count = scanned;
    ++calls;
  });

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);
  NOPE_CHECK(calls > 0);
  NOPE_CHECK_EQ(last_count, 2u);
}

NOPE_TEST(cancels_scan_from_the_progress_sink) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "one.wav"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);

  library->SetScanProgressSink([&](std::uint64_t, const std::string&) {
    library->CancelScan();
  });

  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals),
                NOPEMUSIC_ERROR_CANCELLED);
}

NOPE_TEST(removes_a_track_from_the_library) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "one.wav"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);
  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);

  std::vector<nope::music::TrackRow> rows;
  NOPE_CHECK_EQ(library->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{1});

  NOPE_CHECK_EQ(library->RemoveTrack(rows[0].id), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(library->TrackCount(), 0u);

  NOPE_CHECK_EQ(library->RemoveTrack(rows[0].id), NOPEMUSIC_OK);
}

NOPE_TEST(updates_track_metadata) {
  TempDir temp;
  const fs::path root = temp.path() / "music";
  fs::create_directories(root);
  NOPE_CHECK(CopyFixture("sine_1s.wav", root / "one.wav"));

  std::unique_ptr<nope::music::Library> library;
  const fs::path database = temp.path() / "library.db";
  NOPE_CHECK_EQ(nope::music::Library::Open(ToUtf8(database).c_str(), &library),
                NOPEMUSIC_OK);
  nope::music::ScanTotals totals;
  NOPE_CHECK_EQ(library->Scan(ToUtf8(root).c_str(), &totals), NOPEMUSIC_OK);

  std::vector<nope::music::TrackRow> rows;
  NOPE_CHECK_EQ(library->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{1});

  NOPE_CHECK_EQ(library->UpdateTrackMetadata(rows[0].id, "New title",
                                              "New artist", "New album", 2024),
                NOPEMUSIC_OK);
  rows.clear();
  NOPE_CHECK_EQ(library->QueryTracks(0, 10, &rows), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(rows.size(), std::size_t{1});
  NOPE_CHECK_EQ(rows[0].title, std::string("New title"));
  NOPE_CHECK_EQ(rows[0].artist, std::string("New artist"));
  NOPE_CHECK_EQ(rows[0].album, std::string("New album"));
  NOPE_CHECK_EQ(rows[0].year, 2024);
  NOPE_CHECK_EQ(library->ArtistCount(), 1u);
  NOPE_CHECK_EQ(library->AlbumCount(), 1u);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "library_test");
}
