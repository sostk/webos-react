#pragma once
// WebOSIntl: the parts of Intl that Hermes has no constructor for (PluralRules, RelativeTimeFormat,
// ListFormat, Locale's likely subtags), from the TV's ICU through the ICU bridge. The JS classes
// are react-native-webos/intl.js, installed by setUpGlobals.
#include <ReactCommon/TurboModule.h>

namespace rnwebos {

class IntlModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSIntl";
  explicit IntlModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker);
};

} // namespace rnwebos
