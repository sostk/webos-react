// BackHandler's fallback: JS calls invokeDefaultBackPressHandler() when no listener consumed the
// remote's BACK key. On webOS, BACK at the root of an app leaves the app.
#pragma once
#include <FBReactNativeSpecJSI.h>
#include <functional>

namespace rnwebos {

class DeviceEventManagerModule
    : public facebook::react::NativeDeviceEventManagerCxxSpec<DeviceEventManagerModule> {
 public:
  DeviceEventManagerModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, std::function<void()> onDefaultBack)
      : NativeDeviceEventManagerCxxSpec(std::move(jsInvoker)), onDefaultBack_(std::move(onDefaultBack)) {}
  void invokeDefaultBackPressHandler(facebook::jsi::Runtime&) {
    if (onDefaultBack_) onDefaultBack_();
  }

 private:
  std::function<void()> onDefaultBack_;
};

} // namespace rnwebos
