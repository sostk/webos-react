// WebOSAlert: show({title, message, buttons: [text], cancelIndex, destructive: [i], cancelable}, cb)
// cb(index) with the chosen button, or cb(-1) when dismissed. Drawn by render/DialogOverlay.
#pragma once
#include "../render/DialogOverlay.h"
#include <ReactCommon/TurboModule.h>

namespace rnwebos {

class AlertModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSAlert";
  AlertModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, DialogOverlay& overlay);

 private:
  DialogOverlay& overlay_;
};

} // namespace rnwebos
