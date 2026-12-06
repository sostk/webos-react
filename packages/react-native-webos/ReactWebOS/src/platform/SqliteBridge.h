// SQLite from the TV's own libsqlite3 (platform/SqliteBridge.cpp): the runtime calls sqlite3_*
// as usual and each call goes to the TV's library, or to an emulation where its version lacks the
// function.
#pragma once
#include <string>

namespace rnwebos::sqlite {

// the TV's SQLite version number (3023001 for 3.23.1), 0 when the TV has no libsqlite3
int version();
// whether the TV's libsqlite3 has this C function (not counting the emulations)
bool has(const char* function);
// the SQL functions added to connections because the TV's SQLite lacks them ("json, sqrt, ...")
std::string addedFunctions();

} // namespace rnwebos::sqlite
