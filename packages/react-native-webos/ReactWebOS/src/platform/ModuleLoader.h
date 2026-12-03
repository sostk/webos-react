#pragma once
// Third-party native modules: shared libraries in <app>/lib/modules/*.so, built with the SDK
// (react-native-webos/sdk: NativeModule.h, cmake/NativeModule.cmake). Loaded once at start; a
// library built for another runtime ABI is skipped with a log line.
#include <ReactCommon/CallInvoker.h>
#include <ReactCommon/TurboModule.h>

#include <memory>
#include <string>

namespace rnwebos {

// dlopens every lib/modules/*.so beside the executable (alphabetical); safe to call more than once
void loadNativeModuleLibraries(const std::string& appDir);
// the loaded module of that name, a new instance; nullptr if none has it
std::shared_ptr<facebook::react::TurboModule> createLoadedNativeModule(
    const std::string& name, const std::shared_ptr<facebook::react::CallInvoker>& jsInvoker);

} // namespace rnwebos
