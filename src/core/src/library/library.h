#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "status.h"

namespace nope::music {

class Database;

struct ScanTotals {
  std::uint64_t added = 0;
  std::uint64_t updated = 0;
  std::uint64_t skipped = 0;
  std::uint64_t missing = 0;
};

// SQLite-backed media library. Scan() is synchronous and runs the increments
// described in CRAFTS.md 6.2: size+mtime unchanged means skipped, absent files
// are flagged missing instead of deleted.
class Library {
 public:
  ~Library();

  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

  static nope_music_status Open(const char* database_path_utf8,
                                std::unique_ptr<Library>* out);

  nope_music_status Scan(const char* root_utf8, ScanTotals* totals);
  std::uint64_t TrackCount() const;

 private:
  explicit Library(std::unique_ptr<Database> database);

  std::unique_ptr<Database> database_;
};

}  // namespace nope::music
