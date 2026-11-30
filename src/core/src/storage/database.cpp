#include "storage/database.h"

#include <sqlite3.h>

#include "util/logging.h"

namespace nope::music {

Database::~Database() {
  if (handle_ != nullptr) {
    sqlite3_close(handle_);
    handle_ = nullptr;
  }
}

nope_music_status Database::Open(const char* path_utf8,
                                 std::unique_ptr<Database>* out) {
  if (path_utf8 == nullptr || out == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  auto database = std::unique_ptr<Database>(new Database());
  const int result = sqlite3_open_v2(
      path_utf8, &database->handle_,
      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
      nullptr);
  if (result != SQLITE_OK || database->handle_ == nullptr) {
    database->last_error_ =
        database->handle_ != nullptr ? sqlite3_errmsg(database->handle_)
                                     : "sqlite open failed";
    return NOPE_MUSIC_ERROR_IO;
  }

  if (!database->Exec("PRAGMA journal_mode=WAL;") ||
      !database->Exec("PRAGMA synchronous=NORMAL;") ||
      !database->Exec("PRAGMA foreign_keys=ON;") ||
      !database->Exec("PRAGMA busy_timeout=5000;")) {
    return NOPE_MUSIC_ERROR_IO;
  }

  *out = std::move(database);
  return NOPE_MUSIC_OK;
}

bool Database::Exec(const char* sql) {
  if (handle_ == nullptr || sql == nullptr) {
    return false;
  }
  char* message = nullptr;
  const int result = sqlite3_exec(handle_, sql, nullptr, nullptr, &message);
  if (result != SQLITE_OK) {
    last_error_ = message != nullptr ? message : sqlite3_errmsg(handle_);
    Log(LogLevel::kError, "sqlite: " + last_error_);
    if (message != nullptr) {
      sqlite3_free(message);
    }
    return false;
  }
  return true;
}

std::int64_t Database::LastInsertRowId() const {
  return handle_ != nullptr ? sqlite3_last_insert_rowid(handle_) : 0;
}

int Database::Changes() const {
  return handle_ != nullptr ? sqlite3_changes(handle_) : 0;
}

Statement::Statement(Database& database, const char* sql) {
  if (database.handle() == nullptr || sql == nullptr) {
    return;
  }
  if (sqlite3_prepare_v2(database.handle(), sql, -1, &statement_, nullptr) !=
      SQLITE_OK) {
    last_error_ = sqlite3_errmsg(database.handle());
    statement_ = nullptr;
  }
}

Statement::~Statement() {
  if (statement_ != nullptr) {
    sqlite3_finalize(statement_);
  }
}

void Statement::BindText(int index, const std::string& value) {
  if (statement_ != nullptr) {
    sqlite3_bind_text(statement_, index, value.c_str(),
                      static_cast<int>(value.size()), SQLITE_TRANSIENT);
  }
}

void Statement::BindInt64(int index, std::int64_t value) {
  if (statement_ != nullptr) {
    sqlite3_bind_int64(statement_, index, value);
  }
}

void Statement::BindNull(int index) {
  if (statement_ != nullptr) {
    sqlite3_bind_null(statement_, index);
  }
}

bool Statement::Step() {
  if (statement_ == nullptr) {
    return false;
  }
  const int result = sqlite3_step(statement_);
  if (result == SQLITE_ROW) {
    return true;
  }
  if (result != SQLITE_DONE) {
    last_error_ = sqlite3_errmsg(sqlite3_db_handle(statement_));
  }
  return false;
}

bool Statement::Execute() {
  if (statement_ == nullptr) {
    return false;
  }
  const int result = sqlite3_step(statement_);
  if (result == SQLITE_DONE) {
    return true;
  }
  last_error_ = sqlite3_errmsg(sqlite3_db_handle(statement_));
  return false;
}

std::int64_t Statement::ColumnInt64(int index) const {
  return statement_ != nullptr ? sqlite3_column_int64(statement_, index) : 0;
}

bool Statement::ColumnIsNull(int index) const {
  return statement_ == nullptr ||
         sqlite3_column_type(statement_, index) == SQLITE_NULL;
}

std::string Statement::ColumnText(int index) const {
  if (statement_ == nullptr) {
    return std::string();
  }
  const auto* text = reinterpret_cast<const char*>(
      sqlite3_column_text(statement_, index));
  const int bytes = sqlite3_column_bytes(statement_, index);
  if (text == nullptr || bytes <= 0) {
    return std::string();
  }
  return std::string(text, static_cast<std::size_t>(bytes));
}

void Statement::Reset() {
  if (statement_ != nullptr) {
    sqlite3_reset(statement_);
    sqlite3_clear_bindings(statement_);
  }
}

}  // namespace nope::music
