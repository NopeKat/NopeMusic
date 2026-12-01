#include "library/schema.h"

#include <string>

#include "storage/database.h"

namespace nope::music {

namespace {

constexpr int kSchemaVersion = 3;

const char* kSchemaSql = R"sql(
CREATE TABLE IF NOT EXISTS meta (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS tracks (
  id INTEGER PRIMARY KEY,
  path_key TEXT NOT NULL UNIQUE,
  size INTEGER NOT NULL DEFAULT 0,
  mtime INTEGER NOT NULL DEFAULT 0,
  duration_ms INTEGER NOT NULL DEFAULT 0,
  codec TEXT NOT NULL DEFAULT '',
  title TEXT NOT NULL DEFAULT '',
  artist TEXT NOT NULL DEFAULT '',
  album TEXT NOT NULL DEFAULT '',
  track_no INTEGER NOT NULL DEFAULT 0,
  disc_no INTEGER NOT NULL DEFAULT 0,
  year INTEGER NOT NULL DEFAULT 0,
  cover_id INTEGER,
  missing INTEGER NOT NULL DEFAULT 0,
  last_seen_at INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_tracks_path_key ON tracks(path_key);
CREATE INDEX IF NOT EXISTS idx_tracks_missing ON tracks(missing);

CREATE TABLE IF NOT EXISTS albums (
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL DEFAULT '',
  album_artist TEXT NOT NULL DEFAULT '',
  year INTEGER NOT NULL DEFAULT 0,
  cover_id INTEGER
);

CREATE TABLE IF NOT EXISTS artists (
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS playlists (
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS playlist_items (
  id INTEGER PRIMARY KEY,
  playlist_id INTEGER NOT NULL,
  track_id INTEGER NOT NULL,
  position INTEGER NOT NULL DEFAULT 0,
  FOREIGN KEY (playlist_id) REFERENCES playlists(id) ON DELETE CASCADE,
  FOREIGN KEY (track_id) REFERENCES tracks(id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS covers (
  id INTEGER PRIMARY KEY,
  hash TEXT NOT NULL DEFAULT '',
  width INTEGER NOT NULL DEFAULT 0,
  height INTEGER NOT NULL DEFAULT 0,
  file TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS scan_roots (
  id INTEGER PRIMARY KEY,
  path TEXT NOT NULL DEFAULT '',
  enabled INTEGER NOT NULL DEFAULT 1,
  last_scan_at INTEGER NOT NULL DEFAULT 0
);

CREATE UNIQUE INDEX IF NOT EXISTS ux_covers_hash ON covers(hash);
CREATE UNIQUE INDEX IF NOT EXISTS ux_artists_name ON artists(name);
CREATE UNIQUE INDEX IF NOT EXISTS ux_albums_name_artist
  ON albums(name, album_artist);
)sql";

// Columns added after the first release. ALTER TABLE has no IF NOT EXISTS, so
// each one is checked against PRAGMA table_info first; that also makes a
// half-applied migration safe to rerun.
struct AddedColumn {
  const char* table;
  const char* name;
  const char* definition;
};

constexpr AddedColumn kAddedColumns[] = {
    {"tracks", "sample_rate", "INTEGER NOT NULL DEFAULT 0"},
    {"tracks", "bits_per_sample", "INTEGER NOT NULL DEFAULT 0"},
    {"tracks", "play_count", "INTEGER NOT NULL DEFAULT 0"},
    {"tracks", "last_played_at", "INTEGER NOT NULL DEFAULT 0"},
    {"tracks", "added_at", "INTEGER NOT NULL DEFAULT 0"},
};

bool ColumnExists(Database& database, const char* table, const char* column) {
  const std::string pragma = std::string("PRAGMA table_info(") + table + ");";
  Statement statement(database, pragma.c_str());
  if (!statement.valid()) {
    return false;
  }
  while (statement.Step()) {
    if (statement.ColumnText(1) == column) {
      return true;
    }
  }
  return false;
}

bool ApplyAddedColumns(Database& database) {
  for (const AddedColumn& column : kAddedColumns) {
    if (ColumnExists(database, column.table, column.name)) {
      continue;
    }
    const std::string sql = std::string("ALTER TABLE ") + column.table +
                            " ADD COLUMN " + column.name + " " +
                            column.definition + ";";
    if (!database.Exec(sql.c_str())) {
      return false;
    }
  }
  return true;
}

}  // namespace

nopemusic_status InitializeSchema(Database& database) {
  if (!database.Exec(kSchemaSql)) {
    return NOPEMUSIC_ERROR_IO;
  }

  Statement read(database,
                 "SELECT value FROM meta WHERE key = 'schema_version';");
  if (!read.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }

  int version = 0;
  if (read.Step()) {
    version = static_cast<int>(read.ColumnInt64(0));
  } else {
    Statement insert(
        database,
        "INSERT INTO meta(key, value) VALUES('schema_version', ?1);");
    if (!insert.valid()) {
      return NOPEMUSIC_ERROR_IO;
    }
    insert.BindText(1, std::to_string(kSchemaVersion));
    if (insert.Step()) {
      return NOPEMUSIC_ERROR_INTERNAL;
    }
    version = kSchemaVersion;
  }

  if (version > kSchemaVersion) {
    return NOPEMUSIC_ERROR_INTERNAL;
  }
  // Runs on every open: a fresh database gets the columns the CREATE TABLE
  // above predates, and an older one is upgraded in place.
  if (!ApplyAddedColumns(database)) {
    return NOPEMUSIC_ERROR_IO;
  }
  if (version < kSchemaVersion) {
    // Rows indexed before added_at existed have no add date of their own; the
    // last time the scanner saw them is the closest signal available, and the
    // shell falls back to id order within the same timestamp.
    database.Exec(
        "UPDATE tracks SET added_at = last_seen_at "
        "WHERE added_at = 0 AND last_seen_at > 0;");

    Statement update(
        database,
        "UPDATE meta SET value = ?1 WHERE key = 'schema_version';");
    if (!update.valid()) {
      return NOPEMUSIC_ERROR_IO;
    }
    update.BindText(1, std::to_string(kSchemaVersion));
    if (!update.Execute()) {
      return NOPEMUSIC_ERROR_IO;
    }
  }
  return NOPEMUSIC_OK;
}

}  // namespace nope::music
