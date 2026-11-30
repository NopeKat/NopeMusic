#include "library/schema.h"

#include <string>

#include "storage/database.h"

namespace nope::music {

namespace {

constexpr int kSchemaVersion = 2;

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

}  // namespace

nope_music_status InitializeSchema(Database& database) {
  if (!database.Exec(kSchemaSql)) {
    return NOPE_MUSIC_ERROR_IO;
  }

  Statement read(database,
                 "SELECT value FROM meta WHERE key = 'schema_version';");
  if (!read.valid()) {
    return NOPE_MUSIC_ERROR_IO;
  }

  int version = 0;
  if (read.Step()) {
    version = static_cast<int>(read.ColumnInt64(0));
  } else {
    Statement insert(
        database,
        "INSERT INTO meta(key, value) VALUES('schema_version', ?1);");
    if (!insert.valid()) {
      return NOPE_MUSIC_ERROR_IO;
    }
    insert.BindText(1, std::to_string(kSchemaVersion));
    if (insert.Step()) {
      return NOPE_MUSIC_ERROR_INTERNAL;
    }
    version = kSchemaVersion;
  }

  if (version > kSchemaVersion) {
    return NOPE_MUSIC_ERROR_INTERNAL;
  }
  if (version < kSchemaVersion) {
    Statement update(
        database,
        "UPDATE meta SET value = ?1 WHERE key = 'schema_version';");
    if (!update.valid()) {
      return NOPE_MUSIC_ERROR_IO;
    }
    update.BindText(1, std::to_string(kSchemaVersion));
    if (!update.Execute()) {
      return NOPE_MUSIC_ERROR_IO;
    }
  }
  return NOPE_MUSIC_OK;
}

}  // namespace nope::music
