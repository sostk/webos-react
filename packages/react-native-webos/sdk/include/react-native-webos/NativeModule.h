#pragma once
// Native modules for react-native-webos, built apart from the runtime: a shared library in the app's
// lib/modules/ that the runtime loads at start and asks for TurboModules by name. Build one with
// sdk/cmake/NativeModule.cmake (rnwebos_native_module), which uses the runtime's toolchain and
// headers. The module carries its own libstdc++ and its own copy of JSI's and TurboModule's few
// out-of-line functions; everything that crosses into the runtime (jsi::Runtime, TurboModule,
// CallInvoker) does so through virtual calls, so the runtime exports nothing for it.
//
//   #include <react-native-webos/NativeModule.h>
//   class Hello : public facebook::react::TurboModule { ... };
//   RNW_NATIVE_MODULES({"Hello", [](auto jsInvoker) -> std::shared_ptr<facebook::react::TurboModule> {
//     return std::make_shared<Hello>(jsInvoker);
//   }});
//
// A library that registers no TurboModules (only, say, Nitro Hybrid Objects from a static
// initializer) still says it was built for this runtime: RNW_NATIVE_MODULES().
//
// The runtime sets RNW_DATA_DIR to the app's data directory, where a module may keep files: the
// app's own directory when it is writable (it survives reinstalls and goes with the app), else its
// jail's root.
//
// The runtime loads a module only if it was built for the same ABI (RNW_MODULE_ABI: this API's
// version, React Native's, the compiler's and the C++ string ABI): rebuild modules with each runtime.
#include <ReactCommon/CallInvoker.h>
#include <ReactCommon/TurboModule.h>
#include <cxxreact/ReactNativeVersion.h>

#include <memory>

#define RNW_STR2(x) #x
#define RNW_STR(x) RNW_STR2(x)
#define RNW_MODULE_ABI                                                                                    \
  "rnwebos-module/1 react-native/" RNW_STR(REACT_NATIVE_VERSION_MAJOR) "." RNW_STR(                       \
      REACT_NATIVE_VERSION_MINOR) "." RNW_STR(REACT_NATIVE_VERSION_PATCH) " gcc/" __VERSION__ " cxx11abi/" \
      RNW_STR(_GLIBCXX_USE_CXX11_ABI)

namespace rnwebos {

using NativeModuleFactory =
    std::shared_ptr<facebook::react::TurboModule> (*)(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);

struct NativeModuleEntry {
  const char* name;           // the name JS asks for: TurboModuleRegistry.get(name)
  NativeModuleFactory create; // a new instance for this JS runtime
};

// What the library exports (rnw_native_modules): its ABI and its modules, ending with {nullptr, nullptr}
struct NativeModuleLibrary {
  const char* abi;
  const NativeModuleEntry* modules;
};

} // namespace rnwebos

#define RNW_NATIVE_MODULES(...)                                                                \
  extern "C" __attribute__((visibility("default"))) const rnwebos::NativeModuleLibrary*         \
  rnw_native_modules() {                                                                       \
    static const rnwebos::NativeModuleEntry entries[] = {__VA_ARGS__ __VA_OPT__(, ){nullptr, nullptr}}; \
    static const rnwebos::NativeModuleLibrary library{RNW_MODULE_ABI, entries};                \
    return &library;                                                                           \
  }
