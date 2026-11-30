#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "status.h"

struct sqlite3;
struct sqlite3_stmt;

namespace nope::music {

// Thin RAII wrapper around a single SQLite connection. The media library keeps
// one connection per handle and writes from one thread.
class Database {
 public:
  Database() = default;
  ~Database();

  Database(const Database&) = delete;
  Database& operator=(const Database&) = delete;

  static nope_music_status Open(const char* path_utf8,
                                std::unique_ptr<Database>* out);

  sqlite3* handle() const { return handle_; }
  bool Exec(const char* sql);
  std::int64_t LastInsertRowId() const;
  int Changes() const;
  const std::string& last_error() const { return last_error_; }

 private:
  sqlite3* handle_ = nullptr;
  std::string last_error_;
};

// RAII prepared statement. Reset() rewinds it for the next row set.
class Statement {
 public:
  Statement(Database& database, const char* sql);
  ~Statement();

  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;

  bool valid() const { return statement_ != nullptr; }
  void BindText(int index, const std::string& value);
  void BindInt64(int index, std::int64_t value);
  void BindNull(int index);
  // Returns true when a row is available, false on completion or error.
  bool Step();
  // Runs a statement that returns no rows; true only on SQLITE_DONE.
  bool Execute();
  std::int64_t ColumnInt64(int index) const;
  std::string ColumnText(int index) const;
  bool ColumnIsNull(int index) const;
  void Reset();
  const std::string& last_error() const { return last_error_; }

 private:
  sqlite3_stmt* statement_ = nullptr;
  std::string last_error_;
};

}  // namespace nope::music
