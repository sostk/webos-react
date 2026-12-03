# Native modules for react-native-webos

A native module is a shared library that an app (or a library it depends on) ships next to its JS.
The runtime loads every `lib/modules/*.so` of the app at start and gives JS the TurboModules they
register, through `TurboModuleRegistry.get(name)` as on Android and iOS. Nothing has to be built
into the runtime itself.

## Writing one

```cpp
#include <react-native-webos/NativeModule.h>

class Hello : public facebook::react::TurboModule {
 public:
  explicit Hello(std::shared_ptr<facebook::react::CallInvoker> jsInvoker) : TurboModule("Hello", jsInvoker) {
    methodMap_["add"] = MethodMetadata{2, [](facebook::jsi::Runtime&, TurboModule&, const facebook::jsi::Value* a, size_t) {
      return facebook::jsi::Value(a[0].asNumber() + a[1].asNumber());
    }};
  }
};

RNW_NATIVE_MODULES({"Hello", [](std::shared_ptr<facebook::react::CallInvoker> jsInvoker)
                               -> std::shared_ptr<facebook::react::TurboModule> {
  return std::make_shared<Hello>(jsInvoker);
}})
```

A module may also install JSI globals from one of its methods (a `jsi::HostObject`, as MMKV and
other JSI libraries do), and call back into JS from other threads with `jsInvoker_->invokeAsync`.
`example/` has a module that does each of these.

## Building one

```cmake
cmake_minimum_required(VERSION 3.20)
project(hello CXX)
include(<react-native-webos>/sdk/cmake/NativeModule.cmake)
rnwebos_native_module(hello src/Hello.cpp)
```

```sh
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/webos.toolchain.cmake
cmake --build build
cp build/libhello.so <app>/webos/modules/
```

The toolchain is the runtime's: the webosbrew NDK (`WEBOS_SDK`, default `~/webos-ndk/...`), glibc
2.12, so a module loads on webOS 1 and later. The headers come from this repository's
`third_party` (run `scripts/fetch-deps.sh` once).

## Files

The runtime sets `RNW_DATA_DIR` before it loads modules: the app's data directory, where a module
may keep files. It is `<app>/.data` when the app's directory is writable (Developer Mode and
Homebrew Channel installs: kept across reinstalls and firmware updates, removed with the app), else
`/.data` in the app's jail. Apps run jailed, as their own user: `/tmp` is writable but cleared at
reboot.

## Libraries other modules link against

`rnwebos_native_module(<target> SHARED_API ...)` keeps a library's symbols visible, for a core that
other modules link with `target_link_libraries` (as `packages/react-native-webos/modules` does for
Nitro: `libNitroMmkv.so` needs `libNitroModules.so`, so both share one registry). Every module
finds such libraries beside it (`$ORIGIN`). A library that registers no TurboModules of its own
still declares `RNW_NATIVE_MODULES()`.

## Packaging

`react-native package-webos` / `run-webos` copy `webos/modules/*.so` from the app and from each of
its dependencies into the package's `lib/modules/`. A library ships its prebuilt module in its own
`webos/modules/`.

## The ABI

A module carries its own libstdc++ (static) and its own copy of the few out-of-line functions of
JSI and `TurboModule`; it exports only `rnw_native_modules`. What crosses into the runtime
(`jsi::Runtime`, `TurboModule`, `CallInvoker`, `jsi::HostObject`) does so through virtual calls, so
the runtime exports nothing for modules and they don't grow it.

The two sides must agree on those classes' layout, so a module is loaded only when its
`RNW_MODULE_ABI` (this API's version, React Native's version, the GCC version and the C++ string ABI)
equals the runtime's; otherwise the runtime logs
`[modules] libx.so: built for "...", this runtime is "...": rebuild it with this runtime's SDK`.
Rebuild modules when the runtime moves to a new React Native or compiler.

Not available to modules: folly's out-of-line code (`folly::dynamic` and friends) and the rest of
React Native's C++ (Fabric, components).
