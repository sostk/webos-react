// Core native modules of the webOS platform (no codegen: hand-written TurboModules).
//   PlatformConstants  getConstants() -> {reactNativeVersion, isTesting, isDisableAnimations,
//                                        osName, osVersion, firmwareVersion, model, board}
//   WebOSApp           exitApp()
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>

namespace rnwebos {

class PlatformConstantsModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "PlatformConstants";
  explicit PlatformConstantsModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);
};

class WebOSAppModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSApp";
  WebOSAppModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, std::function<void()> exitApp);

 private:
  std::function<void()> exitApp_;
};

} // namespace rnwebos
