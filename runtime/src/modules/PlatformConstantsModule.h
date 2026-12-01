// PlatformConstants for webOS. JS bundles are built for the Android platform, so this implements
// that spec, with uiMode "tv" (=> Platform.isTV), the real React Native version (upstream's C++
// module reports the 1000.0.0 placeholder) and the TV's webOS release and board from nyx.
#pragma once
#include <react/coremodules/PlatformConstantsModule.h>

namespace rnwebos {

class WebOSPlatformConstantsModule
    : public facebook::react::NativePlatformConstantsAndroidCxxSpec<WebOSPlatformConstantsModule> {
 public:
  explicit WebOSPlatformConstantsModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker)
      : NativePlatformConstantsAndroidCxxSpec(std::move(jsInvoker)) {}
  std::string getAndroidID(facebook::jsi::Runtime&) { return ""; }
  facebook::react::PlatformConstantsAndroid getConstants(facebook::jsi::Runtime& rt);
};

} // namespace rnwebos
