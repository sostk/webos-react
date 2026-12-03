// Core native modules of the webOS platform (no codegen: hand-written TurboModules).
//   PlatformConstants  getConstants() -> {reactNativeVersion, isTesting, isDisableAnimations,
//                                        osName, osVersion, firmwareVersion, model, board}
//   WebOSApp           exitApp(), setKeepScreenOn(on), getAppState() -> 'active' | 'background',
//                      getLaunchParams() -> JSON string (the parameters this process was launched with),
//                      getPreviousCrash() -> JSON string or "null" (platform/CrashReport.h)
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include <string>

namespace rnwebos {

// The app id the app manager launched us as (also exposed as PlatformConstants.appId).
void setLaunchedAppId(std::string appId);
const std::string& launchedAppId();
// AppState: "active" or "background" (set by the UI loop from SDL's lifecycle events)
void setAppState(const char* state);
const char* appState();
// The launch parameters (JSON), for Linking.getInitialURL
void setLaunchParamsJson(std::string json);

class PlatformConstantsModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "PlatformConstants";
  explicit PlatformConstantsModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);
};

// DevSettings when the app is NOT connected to Metro: a development JS bundle still calls it
// (TurboModuleRegistry.getEnforcing), so every method exists and does nothing.
class DevSettingsStubModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "DevSettings";
  explicit DevSettingsStubModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker)
      : TurboModule(kModuleName, std::move(jsInvoker)) {}
  facebook::jsi::Value get(facebook::jsi::Runtime& rt, const facebook::jsi::PropNameID& name) override;
};

class WebOSAppModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSApp";
  WebOSAppModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, std::function<void()> exitApp);

 private:
  std::function<void()> exitApp_;
};

} // namespace rnwebos
