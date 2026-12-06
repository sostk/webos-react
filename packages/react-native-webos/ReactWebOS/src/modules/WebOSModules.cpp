#include <map>
#include <dlfcn.h>
#include "../platform/CrashReport.h"
#include "WebOSModules.h"
#include "../text/FontManager.h"

#include <atomic>
#include <cxxreact/ReactNativeVersion.h>
#include <folly/json.h>
#include <jsi/JSIDynamic.h>
#include <jsi/jsi.h>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unistd.h>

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

// the zone name, from where /etc/localtime's target (the TV's setting) points: .../zoneinfo/<zone>
std::string timeZone() {
  for (const char* link : {"/var/luna/preferences/localtime", "/etc/localtime"}) {
    char buf[256];
    ssize_t n = readlink(link, buf, sizeof buf - 1);
    if (n <= 0) continue;
    std::string target(buf, size_t(n));
    auto at = target.find("zoneinfo/");
    if (at != std::string::npos) return target.substr(at + 9);
  }
  return {};
}

// the app's appinfo.json, beside the executable
const folly::dynamic& appInfo() {
  static const folly::dynamic info = []() -> folly::dynamic {
    char exe[512];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return folly::dynamic::object();
    std::string dir(exe, size_t(n));
    dir = dir.substr(0, dir.rfind('/'));
    return readJson((dir + "/appinfo.json").c_str());
  }();
  return info;
}

folly::dynamic constants() {
  static const folly::dynamic os = readJson("/var/run/nyx/os_info.json");
  static const folly::dynamic dev = readJson("/var/run/nyx/device_info.json");
  // {"localeInfo": {"locales": {"UI": "en-AU", "FMT": "en-US", ...}, "clock": "locale"|"12"|"24"}, "country": "AUS"}
  const folly::dynamic prefs = readJson("/var/luna/preferences/localeInfo");
  folly::dynamic localeInfo = prefs.getDefault("localeInfo", folly::dynamic::object());
  folly::dynamic locales = localeInfo.getDefault("locales", folly::dynamic::object());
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
      ("appId", g_appId)
      ("appTitle", str(appInfo(), "title"))
      ("appVersion", str(appInfo(), "version"))
      // the TV, for device-info style APIs
      ("model", str(dev, "product_id"))                       // "OLED65C1PTB"
      ("hardwareId", str(dev, "hardware_id"))
      ("deviceId", str(dev, "nduid"))                         // stable per TV
      ("serialNumber", str(dev, "serial_number"))
      ("ramSize", str(dev, "ram_size"))                       // "3 GB"
      ("storageSize", str(dev, "storage_size"))
      ("wifiMac", str(dev, "wifi_addr"))
      ("wiredMac", str(dev, "wired_addr"))
      // the user's settings
      ("locale", str(locales, "UI"))                          // "en-AU": the menu language
      ("formatLocale", str(locales, "FMT"))                   // dates and numbers
      ("audioLocale", str(locales, "AUD"))
      ("clock", str(localeInfo, "clock"))                     // "locale", "12" or "24"
      ("country", str(prefs, "country"))                      // ISO 3166 alpha-3: "AUS"
      ("timeZone", timeZone());                               // "Australia/Hobart"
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
  // fillRandom(arrayBuffer, byteOffset, byteLength): crypto.getRandomValues's bytes
  methodMap_["fillRandom"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    if (n < 3 || !args[0].isObject() || !args[0].getObject(rt).isArrayBuffer(rt))
      throw jsi::JSError(rt, "fillRandom(arrayBuffer, offset, length)");
    auto buffer = args[0].getObject(rt).getArrayBuffer(rt);
    size_t offset = size_t(args[1].asNumber()), length = size_t(args[2].asNumber());
    if (offset + length > buffer.size(rt)) throw jsi::JSError(rt, "fillRandom: out of range");
    static int fd = -1;
    static std::mutex m;
    std::lock_guard lock(m);
    if (fd < 0) fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    uint8_t* p = buffer.data(rt) + offset;
    size_t got = 0;
    while (fd >= 0 && got < length) {
      ssize_t r = read(fd, p + got, length - got);
      if (r <= 0) break;
      got += size_t(r);
    }
    if (got < length) throw jsi::JSError(rt, "fillRandom: /dev/urandom failed");
    return jsi::Value::undefined();
  }};
  // digest(algorithm, input, offset, length, output) -> digest length: a hash by the TV's OpenSSL
  // libcrypto (its curl's). algorithm: 'MD4', 'MD5', 'SHA-1', 'SHA-256', 'SHA-384', 'SHA-512';
  // output: an ArrayBuffer of at least 64 bytes. Throws if libcrypto or the algorithm is missing.
  methodMap_["digest"] = MethodMetadata{5, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    if (n < 5 || !args[0].isString() || !args[1].isObject() || !args[1].getObject(rt).isArrayBuffer(rt) ||
        !args[4].isObject() || !args[4].getObject(rt).isArrayBuffer(rt))
      throw jsi::JSError(rt, "digest(algorithm, input, offset, length, output)");
    using MdFn = const void* (*)();
    using DigestFn = int (*)(const void*, size_t, unsigned char*, unsigned int*, const void*, void*);
    struct Crypto { void* h = nullptr; DigestFn digest = nullptr; };
    static const Crypto crypto = [] {
      Crypto c;
      for (const char* name : {"libcrypto.so.3", "libcrypto.so.1.1", "libcrypto.so.1.0.2", "libcrypto.so.1.0.0",
                               "libcrypto.so.10", "libcrypto.so"})
        if ((c.h = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
      if (c.h) c.digest = reinterpret_cast<DigestFn>(dlsym(c.h, "EVP_Digest"));
      return c;
    }();
    if (!crypto.digest) throw jsi::JSError(rt, "digest: the TV's libcrypto is not available");
    std::string algorithm = args[0].getString(rt).utf8(rt);
    static const std::map<std::string, const char*> kMd = {{"MD4", "EVP_md4"}, {"MD5", "EVP_md5"},
        {"SHA-1", "EVP_sha1"}, {"SHA-256", "EVP_sha256"}, {"SHA-384", "EVP_sha384"}, {"SHA-512", "EVP_sha512"}};
    auto it = kMd.find(algorithm);
    MdFn md = it == kMd.end() ? nullptr : reinterpret_cast<MdFn>(dlsym(crypto.h, it->second));
    if (!md || !md()) throw jsi::JSError(rt, "digest: " + algorithm + " is not available");
    auto input = args[1].getObject(rt).getArrayBuffer(rt);
    auto output = args[4].getObject(rt).getArrayBuffer(rt);
    size_t offset = size_t(args[2].asNumber()), length = size_t(args[3].asNumber());
    if (offset + length > input.size(rt) || output.size(rt) < 64) throw jsi::JSError(rt, "digest: out of range");
    unsigned int size = 0;
    if (!crypto.digest(input.data(rt) + offset, length, output.data(rt), &size, md(), nullptr))
      throw jsi::JSError(rt, "digest: " + algorithm + " failed");
    return jsi::Value(int(size));
  }};
  // registerFont(family, pathOrBytes): a font the app loads at run time (expo-font). A path (relative
  // to the app's directory, or file://) is used where it is; bytes (an ArrayBuffer: a font fetched
  // from Metro in a dev build) are written to a file first.
  methodMap_["registerFont"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    if (n < 2 || !args[0].isString()) throw jsi::JSError(rt, "registerFont(family, path | ArrayBuffer)");
    std::string family = args[0].getString(rt).utf8(rt), path;
    if (args[1].isString()) {
      path = args[1].getString(rt).utf8(rt);
      if (path.rfind("file://", 0) == 0) path = path.substr(7);
      if (!path.empty() && path[0] != '/') path = FontManager::shared().appDir() + "/" + path;
    } else if (args[1].isObject() && args[1].getObject(rt).isArrayBuffer(rt)) {
      auto buffer = args[1].getObject(rt).getArrayBuffer(rt);
      static int serial = 0;
      path = "/tmp/rnwebos-font-" + std::to_string(getpid()) + "-" + std::to_string(++serial) + ".ttf";
      std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(buffer.data(rt)), std::streamsize(buffer.size(rt)));
      if (!out) throw jsi::JSError(rt, "registerFont: can't write " + path);
    } else {
      throw jsi::JSError(rt, "registerFont(family, path | ArrayBuffer)");
    }
    return jsi::Value(FontManager::shared().registerFont(family, path));
  }};
  methodMap_["exitApp"] = MethodMetadata{0, [](jsi::Runtime&, TurboModule& tm, const jsi::Value*, size_t) -> jsi::Value {
    auto& self = static_cast<WebOSAppModule&>(tm);
    if (self.exitApp_) self.exitApp_();
    return jsi::Value::undefined();
  }};
}

} // namespace rnwebos
