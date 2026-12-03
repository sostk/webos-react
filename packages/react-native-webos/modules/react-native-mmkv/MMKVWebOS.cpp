// react-native-mmkv on webOS: its platform context (where MMKV keeps its files) and the
// registration of its Hybrid Objects with Nitro, which Android does in JNI_OnLoad. Built into
// libNitroMmkv.so with react-native-mmkv's C++, its generated specs and Tencent's MMKV core.
#include <react-native-webos/NativeModule.h>

#include <NitroModules/HybridObjectRegistry.hpp>

#include "HybridMMKVFactory.hpp"
#include "HybridMMKVPlatformContextSpec.hpp"

#include <cstdlib>
#include <string>

namespace margelo::nitro::mmkv {

class HybridMMKVPlatformContext : public HybridMMKVPlatformContextSpec {
 public:
  HybridMMKVPlatformContext() : HybridObject(TAG) {}
  // the app's data directory, chosen by the runtime (RNW_DATA_DIR: the app's own directory when
  // writable, which survives reinstalls; else its jail). MMKV adds its own mmkv/ below it.
  std::string getBaseDirectory() override {
    const char* dir = std::getenv("RNW_DATA_DIR");
    return dir && *dir ? dir : "/tmp";
  }
  std::optional<std::string> getAppGroupDirectory() override { return std::nullopt; }
};

namespace {
// at load (dlopen), after libNitroModules.so's own initialisation (a dependency loads first)
[[maybe_unused]] const bool registered = [] {
  HybridObjectRegistry::registerHybridObjectConstructor(
      "MMKVFactory", []() -> std::shared_ptr<HybridObject> { return std::make_shared<HybridMMKVFactory>(); });
  HybridObjectRegistry::registerHybridObjectConstructor(
      "MMKVPlatformContext", []() -> std::shared_ptr<HybridObject> { return std::make_shared<HybridMMKVPlatformContext>(); });
  return true;
}();
} // namespace

} // namespace margelo::nitro::mmkv

RNW_NATIVE_MODULES()
