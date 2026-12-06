// WebOSSQLite: expo-sqlite's native module, over the TV's own SQLite (see SQLiteModule.cpp).
#pragma once
#include <ReactCommon/TurboModule.h>
#include <memory>

namespace rnwebos {

inline constexpr const char* kSQLiteModuleName = "WebOSSQLite";
std::shared_ptr<facebook::react::TurboModule> createSQLiteModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);

} // namespace rnwebos
