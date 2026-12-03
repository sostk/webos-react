#include "LunaServiceModule.h"

#include <ReactCommon/CallInvoker.h>
#include <glib.h>
#include <jsi/jsi.h>
#include <luna-service2/lunaservice.h>

#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <deque>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <unordered_map>

using namespace facebook;

namespace rnwebos {

// One LS2 client on its own GLib main loop thread, shared by all module instances.
class LunaBus {
 public:
  using Reply = std::function<void(std::string payload)>;

  // General calls: an anonymous client (the app id's name is held by the app's own registration).
  static std::shared_ptr<LunaBus> shared() {
    static std::shared_ptr<LunaBus> bus = std::shared_ptr<LunaBus>(new LunaBus(""));
    return bus;
  }
  // The media server: the role appinstalld generates for every app allows the names
  // com.webos.media.client.* with outbound permission to com.webos.media (the identity of LG's
  // media client library), so media calls go through a handle registered under that name.
  static std::shared_ptr<LunaBus> media() {
    static std::shared_ptr<LunaBus> bus =
        std::shared_ptr<LunaBus>(new LunaBus("com.webos.media.client.rn" + std::to_string(getpid())));
    return bus;
  }
  // Calls in the app's own name, for services that check the caller's app id (DB8 keeps an app's
  // data under its id and refuses anonymous clients; the application manager sends relaunch
  // messages to the app's own registerApp subscription). LG's SDL registers the app id on the bus
  // (through libhelpers, already loaded), so the name can't be registered twice: calls go through
  // libhelpers' HLunaServiceCall on that registration. Null when libhelpers is missing.
  static std::shared_ptr<LunaBus> app() {
    static std::shared_ptr<LunaBus> bus = [] {
      auto b = std::shared_ptr<LunaBus>(new LunaBus());
      return b->helpers_.call ? b : nullptr;
    }();
    return bus;
  }
  static std::shared_ptr<LunaBus> forUri(const std::string& uri) {
    if (uri.rfind("luna://com.webos.media/", 0) == 0) return media();
    if (uri.rfind("luna://com.webos.service.db/", 0) == 0 || uri.rfind("luna://com.palm.db/", 0) == 0 ||
        uri.rfind("luna://com.webos.applicationManager/", 0) == 0) // registerApp (relaunch), launch
      if (auto a = app()) return a;
    return shared();
  }
  // which bus issued a token (tokens are unique across buses)
  static std::shared_ptr<LunaBus> owning(unsigned id) {
    for (auto& b : {shared(), media(), app()}) {
      if (!b) continue;
      std::lock_guard lock(b->mutex_);
      if (b->pending_.count(id)) return b;
    }
    return shared();
  }

  // Returns a token (>0) or 0 on failure. One-shot calls are cancelled after the first reply.
  unsigned call(const std::string& uri, const std::string& payload, bool subscribe, Reply onReply) {
    if (!handle_ && !helpers_.call) return 0;
    unsigned id = ++nextId();
    {
      std::lock_guard lock(mutex_);
      pending_[id] = {std::move(onReply), subscribe, 0};
    }
    if (helpers_.call) return callViaHelpers(id, uri, payload, subscribe) ? id : 0;
    auto* req = new Request{this, id, uri, payload, subscribe};
    g_main_context_invoke(context_, &LunaBus::issue, req);
    return id;
  }

  void cancel(unsigned id) {
    if (helpers_.call) {
      HelperCall* hc = nullptr;
      {
        std::lock_guard lock(mutex_);
        pending_.erase(id);
        if (auto it = helperCalls_.find(id); it != helperCalls_.end()) {
          hc = it->second;
          helperCalls_.erase(it);
        }
      }
      if (hc) {
        helpers_.unregister(&hc->ctx);
        std::lock_guard lock(mutex_);
        retire(hc);
      }
      return;
    }
    auto* req = new Request{this, id, {}, {}, false};
    g_main_context_invoke(context_, &LunaBus::doCancel, req);
  }

 private:
  struct Pending { Reply reply; bool subscription; LSMessageToken token; };

  // libhelpers' call context (LG's NDK libhelpers.h, public domain in third_party/tv-native-apis):
  // the reply callback gets a pointer to it as its user data. Padded in case a firmware's is larger.
  struct HContext {
    LSFilterFunc callback;
    int unknown1;
    int unknown2;
    int multiple;
    int isPublic;
    LSMessageToken retToken;
    unsigned char spare[96];
  };
  struct HelperCall {
    HContext ctx; // first: the callback's user data is &ctx
    LunaBus* bus;
    unsigned id;
    std::chrono::steady_clock::time_point retired;
  };
  struct Helpers {
    int (*call)(const char* uri, const char* payload, HContext* ctx) = nullptr;
    int (*unregister)(HContext* ctx) = nullptr;
    const char* (*message)(LSMessage* msg) = nullptr;
  };

  LunaBus() {
    void* lib = dlopen("libhelpers.so.2", RTLD_NOW | RTLD_NOLOAD);
    if (!lib) lib = dlopen("libhelpers.so.2", RTLD_NOW);
    if (!lib) {
      std::fprintf(stderr, "[luna] libhelpers unavailable: calls in the app's name fall back to the anonymous client\n");
      return;
    }
    helpers_.call = reinterpret_cast<decltype(helpers_.call)>(dlsym(lib, "HLunaServiceCall"));
    helpers_.unregister = reinterpret_cast<decltype(helpers_.unregister)>(dlsym(lib, "HUnregisterServiceCallback"));
    helpers_.message = reinterpret_cast<decltype(helpers_.message)>(dlsym(lib, "HLunaServiceMessage"));
    if (!helpers_.call || !helpers_.unregister) helpers_.call = nullptr;
  }

  bool callViaHelpers(unsigned id, const std::string& uri, const std::string& payload, bool subscribe) {
    auto* hc = new HelperCall{};
    hc->ctx.callback = &LunaBus::onHelperReply;
    hc->ctx.multiple = subscribe ? 1 : 0;
    hc->ctx.isPublic = 0;
    hc->bus = this;
    hc->id = id;
    {
      std::lock_guard lock(mutex_);
      helperCalls_[id] = hc;
      sweepRetired();
    }
    if (helpers_.call(uri.c_str(), payload.c_str(), &hc->ctx) != 0) {
      {
        std::lock_guard lock(mutex_);
        pending_.erase(id);
        helperCalls_.erase(id);
      }
      delete hc;
      std::fprintf(stderr, "[luna] HLunaServiceCall failed: %s\n", uri.c_str());
      return false;
    }
    return true;
  }

  static bool onHelperReply(LSHandle*, LSMessage* msg, void* ctx) {
    auto* hc = reinterpret_cast<HelperCall*>(ctx);
    LunaBus* bus = hc->bus;
    unsigned id = hc->id;
    bool subscription = hc->ctx.multiple != 0;
    const char* payload = LSMessageGetPayload(msg);
    if (!subscription) {
      // one reply: the context is freed later, in case libhelpers still reads it after this returns
      std::lock_guard lock(bus->mutex_);
      if (auto it = bus->helperCalls_.find(id); it != bus->helperCalls_.end() && it->second == hc) {
        bus->helperCalls_.erase(it);
        bus->retire(hc);
      }
    }
    bus->deliver(id, payload ? payload : "{}", false);
    return true;
  }

  // mutex_ held, or the call no longer reachable
  void retire(HelperCall* hc) {
    hc->retired = std::chrono::steady_clock::now();
    retired_.push_back(hc);
  }
  void sweepRetired() { // mutex_ held
    auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    while (!retired_.empty() && retired_.front()->retired < cutoff) {
      delete retired_.front();
      retired_.pop_front();
    }
  }

  Helpers helpers_;
  std::unordered_map<unsigned, HelperCall*> helperCalls_;
  std::deque<HelperCall*> retired_;
  struct Request { LunaBus* bus; unsigned id; std::string uri, payload; bool subscribe; };

  explicit LunaBus(const std::string& name) {
    context_ = g_main_context_new();
    loop_ = g_main_loop_new(context_, FALSE);
    LSError err;
    LSErrorInit(&err);
    if (!LSRegister(name.empty() ? nullptr : name.c_str(), &handle_, &err) ||
        !LSGmainContextAttach(handle_, context_, &err)) {
      std::fprintf(stderr, "[luna] LS2 registration failed: %s\n", err.message ? err.message : "?");
      LSErrorFree(&err);
      handle_ = nullptr;
      return;
    }
    thread_ = std::thread([this] { g_main_loop_run(loop_); });
    thread_.detach(); // lives for the process
  }

  static gboolean issue(gpointer data) {
    std::unique_ptr<Request> r(static_cast<Request*>(data));
    LSError err;
    LSErrorInit(&err);
    LSMessageToken token = 0;
    void* ctx = reinterpret_cast<void*>(static_cast<uintptr_t>(r->id));
    bool ok = r->subscribe
        ? LSCall(r->bus->handle_, r->uri.c_str(), r->payload.c_str(), &LunaBus::onReply, ctx, &token, &err)
        : LSCallOneReply(r->bus->handle_, r->uri.c_str(), r->payload.c_str(), &LunaBus::onReply, ctx, &token, &err);
    if (!ok) {
      std::string msg = std::string("{\"returnValue\":false,\"errorText\":\"") + (err.message ? err.message : "LSCall failed") + "\"}";
      LSErrorFree(&err);
      r->bus->deliver(r->id, msg, true);
    } else {
      std::lock_guard lock(r->bus->mutex_);
      if (auto it = r->bus->pending_.find(r->id); it != r->bus->pending_.end()) it->second.token = token;
    }
    return G_SOURCE_REMOVE;
  }

  static gboolean doCancel(gpointer data) {
    std::unique_ptr<Request> r(static_cast<Request*>(data));
    LSMessageToken token = 0;
    {
      std::lock_guard lock(r->bus->mutex_);
      auto it = r->bus->pending_.find(r->id);
      if (it == r->bus->pending_.end()) return G_SOURCE_REMOVE;
      token = it->second.token;
      r->bus->pending_.erase(it);
    }
    LSError err;
    LSErrorInit(&err);
    if (token) LSCallCancel(r->bus->handle_, token, &err);
    LSErrorFree(&err);
    return G_SOURCE_REMOVE;
  }

  static bool onReply(LSHandle*, LSMessage* msg, void* ctx) {
    unsigned id = static_cast<unsigned>(reinterpret_cast<uintptr_t>(ctx));
    const char* payload = LSMessageGetPayload(msg);
    owning(id)->deliver(id, payload ? payload : "{}", false);
    return true;
  }

  void deliver(unsigned id, const std::string& payload, bool final) {
    Reply reply;
    {
      std::lock_guard lock(mutex_);
      auto it = pending_.find(id);
      if (it == pending_.end()) return;
      reply = it->second.reply;
      if (!it->second.subscription || final) pending_.erase(it);
    }
    reply(payload);
  }

  GMainContext* context_ = nullptr;
  GMainLoop* loop_ = nullptr;
  LSHandle* handle_ = nullptr;
  std::thread thread_;
  std::mutex mutex_;
  std::unordered_map<unsigned, Pending> pending_;
  static std::atomic<unsigned>& nextId() { static std::atomic<unsigned> n{0}; return n; }
};

namespace {

std::string argToJson(jsi::Runtime& rt, const jsi::Value& v) {
  if (v.isString()) return v.getString(rt).utf8(rt);
  if (v.isUndefined() || v.isNull()) return "{}";
  auto stringify = rt.global().getPropertyAsObject(rt, "JSON").getPropertyAsFunction(rt, "stringify");
  return stringify.call(rt, v).getString(rt).utf8(rt);
}

jsi::Value parseJson(jsi::Runtime& rt, const std::string& s) {
  auto parse = rt.global().getPropertyAsObject(rt, "JSON").getPropertyAsFunction(rt, "parse");
  try {
    return parse.call(rt, jsi::String::createFromUtf8(rt, s));
  } catch (const jsi::JSError&) {
    return jsi::String::createFromUtf8(rt, s);
  }
}

} // namespace

bool lunaCall(const std::string& uri, const std::string& payload, std::function<void(std::string)> reply) {
  return LunaBus::forUri(uri)->call(uri, payload, false, std::move(reply)) != 0;
}
bool lunaSubscribe(const std::string& uri, const std::string& payload, std::function<void(std::string)> reply) {
  return LunaBus::forUri(uri)->call(uri, payload, true, std::move(reply)) != 0;
}

LunaServiceModule::LunaServiceModule(std::shared_ptr<react::CallInvoker> jsInvoker, EmitDeviceEvent emit)
    : TurboModule(kModuleName, jsInvoker), bus_(LunaBus::shared()), emit_(std::move(emit)) {
  // call(uri, params) -> Promise<object>
  methodMap_["call"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
    auto& self = static_cast<LunaServiceModule&>(tm);
    std::string uri = count > 0 && args[0].isString() ? args[0].getString(rt).utf8(rt) : "";
    std::string payload = count > 1 ? argToJson(rt, args[1]) : "{}";
    auto bus = LunaBus::forUri(uri);
    auto invoker = self.jsInvoker_;
    auto promiseCtor = rt.global().getPropertyAsFunction(rt, "Promise");
    return promiseCtor.callAsConstructor(rt, jsi::Function::createFromHostFunction(
        rt, jsi::PropNameID::forAscii(rt, "executor"), 2,
        [bus, invoker, uri, payload](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* a, size_t) -> jsi::Value {
          auto resolve = std::make_shared<jsi::Function>(a[0].getObject(rt).getFunction(rt));
          auto reject = std::make_shared<jsi::Function>(a[1].getObject(rt).getFunction(rt));
          unsigned id = bus->call(uri, payload, false, [invoker, resolve, reject](std::string reply) {
            invoker->invokeAsync([resolve, reject, reply](jsi::Runtime& rt) {
              jsi::Value v = parseJson(rt, reply);
              bool failed = v.isObject() && v.getObject(rt).hasProperty(rt, "returnValue") &&
                            v.getObject(rt).getProperty(rt, "returnValue").isBool() &&
                            !v.getObject(rt).getProperty(rt, "returnValue").getBool();
              if (failed) {
                auto err = rt.global().getPropertyAsFunction(rt, "Error").callAsConstructor(
                    rt, jsi::String::createFromUtf8(rt, reply)).getObject(rt);
                err.setProperty(rt, "response", v);
                reject->call(rt, err);
              } else {
                resolve->call(rt, v);
              }
            });
          });
          if (!id) {
            auto err = rt.global().getPropertyAsFunction(rt, "Error").callAsConstructor(
                rt, jsi::String::createFromAscii(rt, "luna-service2 unavailable"));
            reject->call(rt, err);
          }
          return jsi::Value::undefined();
        }));
  }};
  // subscribe(uri, params) -> token; replies as 'webosLunaReply' device events
  methodMap_["subscribe"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
    auto& self = static_cast<LunaServiceModule&>(tm);
    std::string uri = count > 0 && args[0].isString() ? args[0].getString(rt).utf8(rt) : "";
    std::string payload = count > 1 ? argToJson(rt, args[1]) : "{}";
    if (payload.find("\"subscribe\"") == std::string::npos && payload.size() > 1 && payload.front() == '{')
      payload = payload.size() == 2 ? "{\"subscribe\":true}" : "{\"subscribe\":true," + payload.substr(1);
    auto emit = self.emit_;
    auto token = std::make_shared<unsigned>(0);
    *token = LunaBus::forUri(uri)->call(uri, payload, true, [emit, token](std::string reply) {
      emit("webosLunaReply", "{\"token\":" + std::to_string(*token) + ",\"payload\":" + reply + "}");
    });
    return jsi::Value(static_cast<double>(*token));
  }};
  methodMap_["cancel"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
    if (count > 0 && args[0].isNumber()) { unsigned t = unsigned(args[0].getNumber()); LunaBus::owning(t)->cancel(t); }
    return jsi::Value::undefined();
  }};
}

} // namespace rnwebos
