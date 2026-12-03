// @react-native-async-storage/async-storage on webOS: the library's native modules, kept in DB8.
//
//   RNAsyncStorage    v3: getValues, setValues, removeValues, getKeys, clearStorage (named
//                     databases) and legacy_multiGet/Set/Remove/Merge, legacy_getAllKeys,
//                     legacy_clear (the v2 store); all return promises
//   RNCAsyncStorage   v2: multiGet, multiSet, multiRemove, multiMerge, getAllKeys, clear with
//                     callbacks; the same store as v3's legacy_* (an app moving to v3 keeps its data)
//
// Why DB8: a Developer Mode app's jail has no writable directory that lasts (HOME is read-only,
// /tmp and /media/developer/temp are cleared), while DB8 keeps an app's objects across relaunches,
// reboots and updates. The app needs "database.operation" in appinfo.json's requiredPermissions,
// and calls DB8 in its own name (LunaBus::app). One kind, "<appId>.asyncstorage:1", holds an
// object per entry: {db, key, k: db + "\x1f" + key, value}.
//
// Reads come from memory: a database's entries are loaded on its first use. Writes change memory
// at once and go to DB8 in order, one batch at a time (each batch is one DB8 transaction); a
// promise resolves when its batch is stored.
#pragma once
#include <ReactCommon/TurboModule.h>
#include <memory>

namespace rnwebos {

class AsyncStorageModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "RNAsyncStorage";
  explicit AsyncStorageModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);
};

class LegacyAsyncStorageModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "RNCAsyncStorage";
  explicit LegacyAsyncStorageModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);
};

} // namespace rnwebos
