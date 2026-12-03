#include "NetInfoModule.h"
#include "LunaServiceModule.h"
#include <folly/json.h>
#include <jsi/JSIDynamic.h>
#include <cstdio>
#include <mutex>

namespace rnwebos {

namespace jsi = facebook::jsi;
namespace react = facebook::react;

namespace {

constexpr const char* kStatusUri = "luna://com.webos.service.connectionmanager/getStatus";

std::mutex g_mutex;
folly::dynamic g_status;      // the manager's last reply (null until the first)
std::string g_lastEmitted;    // the last state sent to JS (JSON)
std::function<void(std::string)> g_emit;

std::string str(const folly::dynamic& o, const char* key) {
  auto* v = o.isObject() ? o.get_ptr(key) : nullptr;
  return v && v->isString() ? v->asString() : std::string();
}
folly::dynamic strOrNull(const folly::dynamic& o, const char* key) {
  std::string s = str(o, key);
  return s.empty() ? folly::dynamic(nullptr) : folly::dynamic(s);
}

// NetInfo's native state for the connection in use, or for one interface ("wifi", "ethernet")
folly::dynamic toState(const folly::dynamic& status, const std::string& requested) {
  const folly::dynamic empty = folly::dynamic::object();
  const folly::dynamic& wired = status.isObject() && status.count("wired") ? status["wired"] : empty;
  const folly::dynamic& wifi = status.isObject() && status.count("wifi") ? status["wifi"] : empty;
  const folly::dynamic& wan = status.isObject() && status.count("wan") ? status["wan"] : empty;
  bool wiredUp = str(wired, "state") == "connected", wifiUp = str(wifi, "state") == "connected";
  bool wanUp = wan.isObject() && wan.getDefault("connected", false).isBool() && wan.getDefault("connected", false).asBool();
  folly::dynamic anyInternet = status.isObject() ? status.getDefault("isInternetConnectionAvailable", nullptr) : nullptr;
  auto reachable = [&](const folly::dynamic& iface) -> folly::dynamic {
    std::string on = str(iface, "onInternet");
    if (on == "yes") return true;
    if (on == "no") return false;
    return anyInternet.isBool() ? anyInternet : folly::dynamic(nullptr);
  };
  auto ipDetails = [&](const folly::dynamic& iface) -> folly::dynamic {
    return folly::dynamic::object("isConnectionExpensive", false)("ipAddress", strOrNull(iface, "ipAddress"))(
        "subnet", strOrNull(iface, "netmask"));
  };
  std::string type = requested;
  if (type.empty()) type = wiredUp ? "ethernet" : wifiUp ? "wifi" : wanUp ? "cellular" : "none";
  folly::dynamic s = folly::dynamic::object("type", type);
  if (type == "ethernet" && wiredUp) {
    s["isConnected"] = true;
    s["isInternetReachable"] = reachable(wired);
    s["details"] = ipDetails(wired);
  } else if (type == "wifi" && wifiUp) {
    s["isConnected"] = true;
    s["isInternetReachable"] = reachable(wifi);
    folly::dynamic d = ipDetails(wifi);
    d["ssid"] = strOrNull(wifi, "ssid");
    for (const char* k : {"bssid", "strength", "frequency", "linkSpeed", "rxLinkSpeed", "txLinkSpeed"}) d[k] = nullptr;
    s["details"] = d;
  } else if (type == "cellular" && wanUp) {
    s["isConnected"] = true;
    s["isInternetReachable"] = anyInternet.isBool() ? anyInternet : folly::dynamic(nullptr);
    s["details"] = folly::dynamic::object("isConnectionExpensive", true)("cellularGeneration", nullptr)("carrier", nullptr);
  } else {
    if (type != "wifi" && type != "ethernet" && type != "cellular") s["type"] = type == "none" ? "none" : "unknown";
    s["isConnected"] = false;
    s["isInternetReachable"] = false;
    s["details"] = nullptr;
  }
  return s;
}

void onStatus(const std::string& reply) {
  folly::dynamic status;
  try { status = folly::parseJson(reply); } catch (...) { return; }
  if (!status.isObject() || !status.getDefault("returnValue", true).asBool()) {
    std::printf("[netinfo] connection manager: %s\n", reply.c_str());
    return;
  }
  std::string json = folly::toJson(toState(status, ""));
  std::function<void(std::string)> emit;
  {
    std::lock_guard lock(g_mutex);
    g_status = status;
    if (json == g_lastEmitted) return;
    bool first = g_lastEmitted.empty();
    g_lastEmitted = json;
    std::printf("[netinfo] %s\n", json.c_str());
    if (first) return; // the starting state: JS asks for it (getCurrentState)
    emit = g_emit;
  }
  if (emit) emit(json);
}

} // namespace

NetInfoModule::NetInfoModule(std::shared_ptr<react::CallInvoker> jsInvoker, std::function<void(std::string)> emit)
    : TurboModule(kModuleName, jsInvoker), invoker_(jsInvoker) {
  static std::once_flag subscribed;
  {
    std::lock_guard lock(g_mutex);
    g_emit = std::move(emit);
  }
  std::call_once(subscribed, [] {
    if (!lunaSubscribe(kStatusUri, R"({"subscribe":true})", onStatus))
      std::printf("[netinfo] the connection manager is unavailable\n");
  });

  methodMap_["configure"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::Value::undefined(); // reachability is the connection manager's: nothing to configure
  }};
  methodMap_["addListener"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::Value::undefined();
  }};
  methodMap_["removeListeners"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return jsi::Value::undefined();
  }};
  methodMap_["getCurrentState"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
    std::string requested = count > 0 && args[0].isString() ? args[0].getString(rt).utf8(rt) : "";
    if (requested != "wifi" && requested != "ethernet" && requested != "cellular") requested.clear();
    auto invoker = static_cast<NetInfoModule&>(tm).invoker_;
    auto ctor = rt.global().getPropertyAsFunction(rt, "Promise");
    return ctor.callAsConstructor(rt, jsi::Function::createFromHostFunction(rt, jsi::PropNameID::forAscii(rt, "executor"), 2,
        [requested, invoker](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* a, size_t) -> jsi::Value {
          auto resolve = std::make_shared<jsi::Function>(a[0].getObject(rt).getFunction(rt));
          folly::dynamic status;
          {
            std::lock_guard lock(g_mutex);
            status = g_status;
          }
          if (!status.isNull()) {
            resolve->call(rt, jsi::valueFromDynamic(rt, toState(status, requested)));
            return jsi::Value::undefined();
          }
          // before the subscription's first reply: ask once
          bool sent = lunaCall(kStatusUri, "{}", [requested, invoker, resolve](std::string reply) {
            folly::dynamic st;
            try { st = folly::parseJson(reply); } catch (...) { st = folly::dynamic::object(); }
            invoker->invokeAsync([requested, resolve, st](jsi::Runtime& rt) {
              resolve->call(rt, jsi::valueFromDynamic(rt, toState(st, requested)));
            });
          });
          if (!sent) resolve->call(rt, jsi::valueFromDynamic(rt, toState(folly::dynamic::object(), "unknown")));
          return jsi::Value::undefined();
        }));
  }};
}

} // namespace rnwebos
