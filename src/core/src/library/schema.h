#pragma once

#include "status.h"

namespace nope::music {

class Database;

// Creates the media library tables and records the schema version. Safe to
// call on an existing database; a future version is rejected.
nopemusic_status InitializeSchema(Database& database);

}  // namespace nope::music
