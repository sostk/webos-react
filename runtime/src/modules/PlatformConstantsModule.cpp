#include "PlatformConstantsModule.h"
#include <cxxreact/ReactNativeVersion.h>
#include <folly/json.h>
#include <fstream>
#include <sstream>

using namespace facebook::react;

namespace rnwebos {

static folly::dynamic readJson(const char* path) {
  std::ifstream f(path);
  if (!f) return folly::dynamic::object();
  std::stringstream ss;
  ss << f.rdbuf();
  try {
    return folly::parseJson(ss.str());
  } catch (...) {
    return folly::dynamic::object();
  }
}

static std::string str(const folly::dynamic& o, const char* key) {
  auto* v = o.get_ptr(key);
  return v && v->isString() ? v->asString() : std::string();
}

PlatformConstantsAndroid WebOSPlatformConstantsModule::getConstants(facebook::jsi::Runtime&) {
  static const folly::dynamic os = readJson("/var/run/nyx/os_info.json");
  static const folly::dynamic dev = readJson("/var/run/nyx/device_info.json");
  std::string prerelease(ReactNativeVersion.Prerelease);
  return PlatformConstantsAndroid{
      .isTesting = false,
      .isDisableAnimations = false,
      .reactNativeVersion = {.major = ReactNativeVersion.Major,
                             .minor = ReactNativeVersion.Minor,
                             .patch = ReactNativeVersion.Patch,
                             .prerelease = prerelease.empty() ? std::nullopt : std::make_optional(0)},
      .Version = 33,
      .Release = str(os, "webos_release"),           // e.g. "6.5.3"
      .Fingerprint = str(os, "webos_imagename") + "/" + str(os, "webos_build_id"),
      .Model = str(dev, "device_name"),               // board, e.g. "o20n"
      .ServerHost = "",
      .uiMode = "tv",
      .Brand = "LG",
      .Manufacturer = "LG Electronics",
  };
}

} // namespace rnwebos
