#include "../platform/CrashReport.h"
#include "WebOSModules.h"

#include <atomic>
#include <cxxreact/ReactNativeVersion.h>
#include <folly/json.h>
#include <jsi/JSIDynamic.h>
#include <jsi/jsi.h>
#include <fstream>
#include <sstream>

using namespace facebook;

namespace rnwebos {
namespace {

std::string g_appId;

folly::dynamic readJson(const char* path) {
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

std::string str(const folly::dynamic& o, const char* key) {
  auto* v = o.get_ptr(key);
  return v && v->isString() ? v->asString() : std::string();
}

folly::dynamic constants() {
  static const folly::dynamic os = readJson("/var/run/nyx/os_info.json");
  static const folly::dynamic dev = readJson("/var/run/nyx/device_info.json");
  const auto& v = react::ReactNativeVersion;
  folly::dynamic prerelease = v.Prerelease.empty() ? folly::dynamic(nullptr) : folly::dynamic(std::string(v.Prerelease));
  return folly::dynamic::object
      ("reactNativeVersion", folly::dynamic::object("major", v.Major)("minor", v.Minor)("patch", v.Patch)("prerelease", prerelease))
      ("isTesting", false)
      ("isDisableAnimations", false)
      ("osName", str(os, "webos_name"))                       // "webOS TV"
      ("osVersion", str(os, "webos_release"))                 // "6.5.3"
      ("firmwareVersion", str(os, "webos_manufacturing_version"))
      ("buildId", str(os, "webos_build_id"))
      ("board", str(dev, "device_name"))                      // e.g. "o20n"
      ("appId", g_appId);
}

} // namespace

void setLaunchedAppId(std::string appId) { g_appId = std::move(appId); }
const std::string& launchedAppId() { return g_appId; }

namespace {
std::atomic<const char*> g_appState{"active"};
std::string g_launchParams = "{}";
} // namespace
void setAppState(const char* state) { g_appState = state; }
const char* appState() { return g_appState; }
void setLaunchParamsJson(std::string json) { g_launchParams = std::move(json); }

PlatformConstantsModule::PlatformConstantsModule(std::shared_ptr<react::CallInvoker> jsInvoker)
    : TurboModule(kModuleName, std::move(jsInvoker)) {
  methodMap_["getConstants"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::valueFromDynamic(rt, constants());
  }};
}

jsi::Value DevSettingsStubModule::get(jsi::Runtime& rt, const jsi::PropNameID& name) {
  return jsi::Function::createFromHostFunction(rt, name, 0,
      [](jsi::Runtime&, const jsi::Value&, const jsi::Value*, size_t) { return jsi::Value::undefined(); });
}

WebOSAppModule::WebOSAppModule(std::shared_ptr<react::CallInvoker> jsInvoker, std::function<void()> exitApp)
    : TurboModule(kModuleName, std::move(jsInvoker)), exitApp_(std::move(exitApp)) {
  methodMap_["getAppState"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::String::createFromAscii(rt, appState());
  }};
  methodMap_["getLaunchParams"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::String::createFromUtf8(rt, g_launchParams);
  }};
  methodMap_["getPreviousCrash"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::String::createFromUtf8(rt, previousCrashJson());
  }};
  methodMap_["exitApp"] = MethodMetadata{0, [](jsi::Runtime&, TurboModule& tm, const jsi::Value*, size_t) -> jsi::Value {
    auto& self = static_cast<WebOSAppModule&>(tm);
    if (self.exitApp_) self.exitApp_();
    return jsi::Value::undefined();
  }};
}

} // namespace rnwebos
