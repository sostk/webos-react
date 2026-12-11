#include "AsyncStorageModule.h"

#include "LunaServiceModule.h"
#include "WebOSModules.h"

#include <ReactCommon/CallInvoker.h>
#include <folly/dynamic.h>
#include <folly/json.h>
#include <jsi/jsi.h>

#include <atomic>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

using namespace facebook;

namespace rnwebos {
namespace {

// DB8's name since webOS 3; webOS 1 and 2 have only the old one
const std::string kDbUri = "luna://com.webos.service.db/";
const std::string kPalmDbUri = "luna://com.palm.db/";
std::atomic<bool> palmDb{false}; // com.webos.service.db was found missing
const std::string kLegacyDb = "\x01legacy"; // the v2 store (v3: legacy_*)
constexpr char kSeparator = '\x1f';          // k = db + separator + key (one indexed lookup)
constexpr size_t kChunk = 100;
constexpr int kKindNotRegistered = -3970;   // DB8's errorCode               // entries per DB8 operation in a batch

using Done = std::function<void(const std::string& error)>; // empty error: success
using Entry = std::pair<std::string, std::optional<std::string>>;

std::string db8Error(const folly::dynamic& reply) {
  std::string text = "DB8 error";
  if (reply.isObject()) {
    if (auto* t = reply.get_ptr("errorText"); t && t->isString()) text = "DB8: " + t->asString();
    if (auto* c = reply.get_ptr("errorCode"); c && c->isNumber()) text += " (" + folly::toJson(*c) + ")";
  }
  if (text.find("permission denied") != std::string::npos)
    text += ". Is \"database.operation\" in appinfo.json's requiredPermissions?";
  return text;
}

// Objects merged as AsyncStorage.mergeItem does: nested objects key by key, anything else replaced.
void deepMerge(folly::dynamic& into, const folly::dynamic& from) {
  for (auto& [k, v] : from.items()) {
    auto* existing = into.get_ptr(k);
    if (existing && existing->isObject() && v.isObject()) deepMerge(*existing, v);
    else into[k] = v;
  }
}

// All state lives on the JS thread: DB8 replies are moved there before they are handled.
class Store {
 public:
  static Store& shared() {
    static Store store;
    return store;
  }
  void setInvoker(std::shared_ptr<react::CallInvoker> invoker) { invoker_ = std::move(invoker); }

  void get(const std::string& db, std::vector<std::string> keys,
           std::function<void(const std::string&, std::vector<std::optional<std::string>>)> done) {
    withDb(db, [keys = std::move(keys), done = std::move(done)](const std::string& error, Values* values) {
      std::vector<std::optional<std::string>> out;
      if (error.empty()) {
        for (auto& key : keys) {
          auto it = values->find(key);
          out.push_back(it == values->end() ? std::nullopt : std::optional<std::string>(it->second));
        }
      }
      done(error, std::move(out));
    });
  }

  // A null value removes the key.
  void set(const std::string& db, std::vector<Entry> entries, Done done) {
    withDb(db, [this, db, entries = std::move(entries), done = std::move(done)](const std::string& error, Values* values) {
      if (!error.empty()) return done(error);
      std::vector<std::string> keys;
      folly::dynamic objects = folly::dynamic::array;
      for (auto& [key, value] : entries) {
        keys.push_back(key);
        if (value) {
          (*values)[key] = *value;
          objects.push_back(folly::dynamic::object("_kind", kind())("db", db)("key", key)("k", db + kSeparator + key)("value", *value));
        } else {
          values->erase(key);
        }
      }
      folly::dynamic ops = removeOps(db, keys);
      for (size_t i = 0; i < objects.size(); i += kChunk) {
        folly::dynamic chunk = folly::dynamic::array;
        for (size_t j = i; j < objects.size() && j < i + kChunk; ++j) chunk.push_back(objects[j]);
        ops.push_back(folly::dynamic::object("method", "put")("params", folly::dynamic::object("objects", std::move(chunk))));
      }
      write(db, std::move(ops), done);
    });
  }

  void remove(const std::string& db, std::vector<std::string> keys, Done done) {
    std::vector<Entry> entries;
    for (auto& key : keys) entries.emplace_back(std::move(key), std::nullopt);
    set(db, std::move(entries), std::move(done));
  }

  void merge(const std::string& db, std::vector<std::pair<std::string, std::string>> pairs, Done done) {
    withDb(db, [this, db, pairs = std::move(pairs), done = std::move(done)](const std::string& error, Values* values) {
      if (!error.empty()) return done(error);
      std::vector<Entry> entries;
      for (auto& [key, value] : pairs) {
        std::string merged = value;
        auto it = values->find(key);
        if (it != values->end()) {
          try {
            folly::dynamic into = folly::parseJson(it->second);
            folly::dynamic from = folly::parseJson(value);
            if (into.isObject() && from.isObject()) {
              deepMerge(into, from);
              merged = folly::toJson(into);
            }
          } catch (...) {
            // not JSON objects: the new value replaces the old, as on the other platforms
          }
        }
        entries.emplace_back(key, std::move(merged));
      }
      set(db, std::move(entries), done);
    });
  }

  void keys(const std::string& db, std::function<void(const std::string&, std::vector<std::string>)> done) {
    withDb(db, [done = std::move(done)](const std::string& error, Values* values) {
      std::vector<std::string> out;
      if (error.empty())
        for (auto& [key, _] : *values) out.push_back(key);
      done(error, std::move(out));
    });
  }

  void clear(const std::string& db, Done done) {
    withDb(db, [this, db, done = std::move(done)](const std::string& error, Values* values) {
      if (!error.empty()) return done(error);
      values->clear();
      folly::dynamic where = folly::dynamic::array(folly::dynamic::object("prop", "db")("op", "=")("val", db));
      write(db, folly::dynamic::array(folly::dynamic::object("method", "del")("params",
          folly::dynamic::object("query", folly::dynamic::object("from", kind())("where", where))("purge", true))), done);
    });
  }

 private:
  using Values = std::map<std::string, std::string>;
  struct Db {
    bool loaded = false, loading = false;
    Values values;
    std::vector<Done> waiters;
  };
  struct Write {
    std::string db;
    folly::dynamic ops;
    Done done;
  };

  std::string kind() const { return launchedAppId() + ".asyncstorage:1"; }

  folly::dynamic removeOps(const std::string& db, const std::vector<std::string>& keys) {
    folly::dynamic ops = folly::dynamic::array;
    for (size_t i = 0; i < keys.size(); i += kChunk) {
      folly::dynamic ks = folly::dynamic::array;
      for (size_t j = i; j < keys.size() && j < i + kChunk; ++j) ks.push_back(db + kSeparator + keys[j]);
      folly::dynamic where = folly::dynamic::array(folly::dynamic::object("prop", "k")("op", "=")("val", std::move(ks)));
      ops.push_back(folly::dynamic::object("method", "del")("params",
          folly::dynamic::object("query", folly::dynamic::object("from", kind())("where", std::move(where)))("purge", true)));
    }
    return ops;
  }

  // One DB8 call; `done` runs on the JS thread with the reply, or an error.
  void call(const std::string& method, const folly::dynamic& params,
            std::function<void(const folly::dynamic&, const std::string&)> done) {
    send(invoker_, method, folly::toJson(params), std::make_shared<std::function<void(const folly::dynamic&, const std::string&)>>(std::move(done)));
  }

  static void send(std::shared_ptr<react::CallInvoker> invoker, const std::string& method, const std::string& params,
                   std::shared_ptr<std::function<void(const folly::dynamic&, const std::string&)>> done) {
    const bool palm = palmDb;
    bool sent = lunaCall((palm ? kPalmDbUri : kDbUri) + method, params, [invoker, method, params, done, palm](std::string reply) {
      invoker->invokeAsync([invoker, method, params, done, palm, reply = std::move(reply)](jsi::Runtime&) {
        folly::dynamic r;
        try {
          r = folly::parseJson(reply);
        } catch (...) {
          return (*done)(nullptr, "DB8: unreadable reply");
        }
        bool ok = r.isObject() && r.getDefault("returnValue", false) == true;
        if (!ok && !palm && db8Error(r).find("Service does not exist") != std::string::npos) {
          if (!palmDb.exchange(true)) std::printf("[storage] no com.webos.service.db: com.palm.db is used\n");
          return send(invoker, method, params, done);
        }
        (*done)(r, ok ? std::string() : db8Error(r));
      });
    });
    if (!sent)
      invoker->invokeAsync([done](jsi::Runtime&) { (*done)(nullptr, "DB8: the service bus is unavailable"); });
  }

  void ensureKind(Done done) {
    if (kindReady_) return done("");
    kindWaiters_.push_back(std::move(done));
    if (kindWaiters_.size() > 1) return; // a putKind is on its way
    folly::dynamic indexes = folly::dynamic::array(
        folly::dynamic::object("name", "k")("props", folly::dynamic::array(folly::dynamic::object("name", "k"))),
        folly::dynamic::object("name", "db")("props", folly::dynamic::array(folly::dynamic::object("name", "db"))));
    call("putKind", folly::dynamic::object("id", kind())("owner", launchedAppId())("indexes", indexes),
         [this](const folly::dynamic&, const std::string& error) {
           if (!error.empty()) std::fprintf(stderr, "[storage] %s\n", error.c_str());
           kindReady_ = error.empty();
           auto waiters = std::move(kindWaiters_);
           kindWaiters_.clear();
           for (auto& w : waiters) w(error);
         });
  }

  void withDb(const std::string& db, std::function<void(const std::string&, Values*)> f) {
    Db& d = dbs_[db];
    if (d.loaded) return f("", &d.values);
    d.waiters.push_back([this, db, f = std::move(f)](const std::string& error) {
      f(error, error.empty() ? &dbs_[db].values : nullptr);
    });
    if (d.loading) return;
    d.loading = true;
    loadPage(db, nullptr);
  }

  void loadPage(const std::string& db, const folly::dynamic& page) {
    folly::dynamic where = folly::dynamic::array(folly::dynamic::object("prop", "db")("op", "=")("val", db));
    folly::dynamic query = folly::dynamic::object("from", kind())("where", where)("limit", 500);
    if (page.isString()) query["page"] = page;
    call("find", folly::dynamic::object("query", query), [this, db, page](const folly::dynamic& r, const std::string& error) {
      if (!error.empty() && !kindReady_ && r.isObject() && r.getDefault("errorCode", 0) == kKindNotRegistered) {
        // the app's first use: register the kind (it is kept from then on), then read again
        return ensureKind([this, db, page](const std::string& error) {
          if (!error.empty()) return loaded(db, error);
          loadPage(db, page);
        });
      }
      if (!error.empty()) return loaded(db, error);
      kindReady_ = true;
      Db& d = dbs_[db];
      if (auto* results = r.get_ptr("results"); results && results->isArray())
        for (auto& o : *results) {
          auto* key = o.get_ptr("key");
          auto* value = o.get_ptr("value");
          if (key && key->isString() && value && value->isString()) d.values[key->asString()] = value->asString();
        }
      auto* next = r.get_ptr("next");
      if (next && next->isString()) loadPage(db, *next);
      else loaded(db, "");
    });
  }

  void loaded(const std::string& db, const std::string& error) {
    Db& d = dbs_[db];
    d.loading = false;
    d.loaded = error.empty();
    if (!d.loaded) {
      std::fprintf(stderr, "[storage] loading failed: %s\n", error.c_str());
      d.values.clear();
    }
    auto waiters = std::move(d.waiters);
    d.waiters.clear();
    for (auto& w : waiters) w(error);
  }

  void write(const std::string& db, folly::dynamic ops, Done done) {
    if (ops.empty()) return done("");
    writes_.push_back({db, std::move(ops), std::move(done)});
    nextWrite();
  }

  void nextWrite() {
    if (writing_ || writes_.empty()) return;
    writing_ = true;
    auto w = std::make_shared<Write>(std::move(writes_.front()));
    writes_.pop_front();
    call("batch", folly::dynamic::object("operations", w->ops), [this, w](const folly::dynamic&, const std::string& error) {
      writing_ = false;
      if (!error.empty()) {
        // memory no longer matches DB8: read the database again on its next use
        std::fprintf(stderr, "[storage] write failed: %s\n", error.c_str());
        Db& d = dbs_[w->db];
        if (!d.loading) {
          d.loaded = false;
          d.values.clear();
        }
      }
      w->done(error);
      nextWrite();
    });
  }

  std::shared_ptr<react::CallInvoker> invoker_;
  bool kindReady_ = false;
  std::vector<Done> kindWaiters_;
  std::unordered_map<std::string, Db> dbs_; // node-based: references stay valid
  std::deque<Write> writes_;
  bool writing_ = false;
};

// ---- JS values ----

std::string str(jsi::Runtime& rt, const jsi::Value& v) {
  return v.isString() ? v.getString(rt).utf8(rt) : std::string();
}

std::vector<std::string> strings(jsi::Runtime& rt, const jsi::Value& v) {
  std::vector<std::string> out;
  if (!v.isObject() || !v.getObject(rt).isArray(rt)) return out;
  auto a = v.getObject(rt).getArray(rt);
  for (size_t i = 0, n = a.size(rt); i < n; ++i) {
    auto item = a.getValueAtIndex(rt, i);
    if (item.isString()) out.push_back(item.getString(rt).utf8(rt));
  }
  return out;
}

// [[key, value], ...]
std::vector<std::pair<std::string, std::string>> pairs(jsi::Runtime& rt, const jsi::Value& v) {
  std::vector<std::pair<std::string, std::string>> out;
  if (!v.isObject() || !v.getObject(rt).isArray(rt)) return out;
  auto a = v.getObject(rt).getArray(rt);
  for (size_t i = 0, n = a.size(rt); i < n; ++i) {
    auto item = a.getValueAtIndex(rt, i);
    if (!item.isObject() || !item.getObject(rt).isArray(rt)) continue;
    auto pair = item.getObject(rt).getArray(rt);
    if (pair.size(rt) < 2) continue;
    out.emplace_back(str(rt, pair.getValueAtIndex(rt, 0)), str(rt, pair.getValueAtIndex(rt, 1)));
  }
  return out;
}

jsi::Value jsString(jsi::Runtime& rt, const std::optional<std::string>& s) {
  return s ? jsi::Value(rt, jsi::String::createFromUtf8(rt, *s)) : jsi::Value::null();
}

jsi::Value keysArray(jsi::Runtime& rt, const std::vector<std::string>& keys) {
  auto a = jsi::Array(rt, keys.size());
  for (size_t i = 0; i < keys.size(); ++i) a.setValueAtIndex(rt, i, jsi::String::createFromUtf8(rt, keys[i]));
  return a;
}

jsi::Value pairsArray(jsi::Runtime& rt, const std::vector<std::string>& keys, const std::vector<std::optional<std::string>>& values) {
  auto a = jsi::Array(rt, keys.size());
  for (size_t i = 0; i < keys.size(); ++i) {
    auto pair = jsi::Array(rt, 2);
    pair.setValueAtIndex(rt, 0, jsi::String::createFromUtf8(rt, keys[i]));
    pair.setValueAtIndex(rt, 1, jsString(rt, i < values.size() ? values[i] : std::nullopt));
    a.setValueAtIndex(rt, i, pair);
  }
  return a;
}

// A rejected promise as the library reads it (AsyncStorageError.nativeError): code, userInfo.type.
jsi::Value storageError(jsi::Runtime& rt, const std::string& message) {
  auto err = rt.global().getPropertyAsFunction(rt, "Error").callAsConstructor(rt, jsi::String::createFromUtf8(rt, message)).getObject(rt);
  err.setProperty(rt, "code", jsi::String::createFromAscii(rt, "AsyncStorageError"));
  auto info = jsi::Object(rt);
  info.setProperty(rt, "type", jsi::String::createFromAscii(rt, "OtherException"));
  err.setProperty(rt, "userInfo", info);
  return err;
}

struct Settle {
  jsi::Runtime* rt;
  std::shared_ptr<jsi::Function> resolve, reject;
  void ok(const jsi::Value& v) const { resolve->call(*rt, v); }
  void fail(const std::string& message) const { reject->call(*rt, storageError(*rt, message)); }
  // resolves with undefined, or rejects with the error
  Done done() const {
    auto self = *this;
    return [self](const std::string& error) { error.empty() ? self.ok(jsi::Value::undefined()) : self.fail(error); };
  }
};

jsi::Value promise(jsi::Runtime& rt, std::function<void(Settle)> start) {
  auto ctor = rt.global().getPropertyAsFunction(rt, "Promise");
  return ctor.callAsConstructor(rt, jsi::Function::createFromHostFunction(rt, jsi::PropNameID::forAscii(rt, "executor"), 2,
      [start = std::move(start)](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* a, size_t) -> jsi::Value {
        start(Settle{&rt, std::make_shared<jsi::Function>(a[0].getObject(rt).getFunction(rt)),
                     std::make_shared<jsi::Function>(a[1].getObject(rt).getFunction(rt))});
        return jsi::Value::undefined();
      }));
}

const jsi::Value& arg(const jsi::Value* args, size_t count, size_t i) {
  static const jsi::Value undefined;
  return i < count ? args[i] : undefined;
}

// v2 callbacks: errors as [{message}] (multi*) or {message} (getAllKeys, clear)
jsi::Value errorObject(jsi::Runtime& rt, const std::string& message) {
  auto o = jsi::Object(rt);
  o.setProperty(rt, "message", jsi::String::createFromUtf8(rt, message));
  return o;
}
jsi::Value errorList(jsi::Runtime& rt, const std::string& message) {
  auto a = jsi::Array(rt, 1);
  a.setValueAtIndex(rt, 0, errorObject(rt, message));
  return a;
}
std::shared_ptr<jsi::Function> callbackArg(jsi::Runtime& rt, const jsi::Value* args, size_t count, size_t i) {
  const auto& v = arg(args, count, i);
  if (!v.isObject() || !v.getObject(rt).isFunction(rt)) return nullptr;
  return std::make_shared<jsi::Function>(v.getObject(rt).getFunction(rt));
}

// a v2 callback(error) for a write: errors as [{message}] (multi*) or {message} (clear)
Done callbackDone(jsi::Runtime* r, std::shared_ptr<jsi::Function> cb, bool list) {
  return [r, cb, list](const std::string& error) {
    if (!cb) return;
    if (error.empty()) cb->call(*r, jsi::Value::null());
    else cb->call(*r, list ? errorList(*r, error) : errorObject(*r, error));
  };
}

} // namespace

AsyncStorageModule::AsyncStorageModule(std::shared_ptr<react::CallInvoker> jsInvoker)
    : TurboModule(kModuleName, jsInvoker) {
  Store::shared().setInvoker(jsInvoker);

  // getValues(db, keys) -> [{key, value | null}] in the order asked
  methodMap_["getValues"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::string db = str(rt, arg(args, count, 0));
    auto keys = strings(rt, arg(args, count, 1));
    return promise(rt, [db, keys](Settle s) {
      Store::shared().get(db, keys, [s, keys](const std::string& error, std::vector<std::optional<std::string>> values) {
        if (!error.empty()) return s.fail(error);
        jsi::Runtime& rt = *s.rt;
        auto a = jsi::Array(rt, keys.size());
        for (size_t i = 0; i < keys.size(); ++i) {
          auto o = jsi::Object(rt);
          o.setProperty(rt, "key", jsi::String::createFromUtf8(rt, keys[i]));
          o.setProperty(rt, "value", jsString(rt, values[i]));
          a.setValueAtIndex(rt, i, o);
        }
        s.ok(jsi::Value(rt, a));
      });
    });
  }};
  // setValues(db, [{key, value}]) -> the entries written
  methodMap_["setValues"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::string db = str(rt, arg(args, count, 0));
    std::vector<Entry> entries;
    const auto& list = arg(args, count, 1);
    if (list.isObject() && list.getObject(rt).isArray(rt)) {
      auto a = list.getObject(rt).getArray(rt);
      for (size_t i = 0, n = a.size(rt); i < n; ++i) {
        auto item = a.getValueAtIndex(rt, i);
        if (!item.isObject()) continue;
        auto o = item.getObject(rt);
        auto value = o.getProperty(rt, "value");
        entries.emplace_back(str(rt, o.getProperty(rt, "key")),
                             value.isString() ? std::optional<std::string>(value.getString(rt).utf8(rt)) : std::nullopt);
      }
    }
    return promise(rt, [db, entries](Settle s) {
      Store::shared().set(db, entries, [s, entries](const std::string& error) {
        if (!error.empty()) return s.fail(error);
        jsi::Runtime& rt = *s.rt;
        auto a = jsi::Array(rt, entries.size());
        for (size_t i = 0; i < entries.size(); ++i) {
          auto o = jsi::Object(rt);
          o.setProperty(rt, "key", jsi::String::createFromUtf8(rt, entries[i].first));
          o.setProperty(rt, "value", jsString(rt, entries[i].second));
          a.setValueAtIndex(rt, i, o);
        }
        s.ok(jsi::Value(rt, a));
      });
    });
  }};
  methodMap_["removeValues"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::string db = str(rt, arg(args, count, 0));
    auto keys = strings(rt, arg(args, count, 1));
    return promise(rt, [db, keys](Settle s) { Store::shared().remove(db, keys, s.done()); });
  }};
  methodMap_["getKeys"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::string db = str(rt, arg(args, count, 0));
    return promise(rt, [db](Settle s) {
      Store::shared().keys(db, [s](const std::string& error, std::vector<std::string> keys) {
        error.empty() ? s.ok(keysArray(*s.rt, keys)) : s.fail(error);
      });
    });
  }};
  methodMap_["clearStorage"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::string db = str(rt, arg(args, count, 0));
    return promise(rt, [db](Settle s) { Store::shared().clear(db, s.done()); });
  }};

  // the v2 store
  methodMap_["legacy_multiGet"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    auto keys = strings(rt, arg(args, count, 0));
    return promise(rt, [keys](Settle s) {
      Store::shared().get(kLegacyDb, keys, [s, keys](const std::string& error, std::vector<std::optional<std::string>> values) {
        error.empty() ? s.ok(pairsArray(*s.rt, keys, values)) : s.fail(error);
      });
    });
  }};
  methodMap_["legacy_multiSet"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::vector<Entry> entries;
    for (auto& [k, v] : pairs(rt, arg(args, count, 0))) entries.emplace_back(k, v);
    return promise(rt, [entries](Settle s) { Store::shared().set(kLegacyDb, entries, s.done()); });
  }};
  methodMap_["legacy_multiRemove"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    auto keys = strings(rt, arg(args, count, 0));
    return promise(rt, [keys](Settle s) { Store::shared().remove(kLegacyDb, keys, s.done()); });
  }};
  methodMap_["legacy_multiMerge"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    auto kv = pairs(rt, arg(args, count, 0));
    return promise(rt, [kv](Settle s) { Store::shared().merge(kLegacyDb, kv, s.done()); });
  }};
  methodMap_["legacy_getAllKeys"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return promise(rt, [](Settle s) {
      Store::shared().keys(kLegacyDb, [s](const std::string& error, std::vector<std::string> keys) {
        error.empty() ? s.ok(keysArray(*s.rt, keys)) : s.fail(error);
      });
    });
  }};
  methodMap_["legacy_clear"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
    return promise(rt, [](Settle s) { Store::shared().clear(kLegacyDb, s.done()); });
  }};
}

LegacyAsyncStorageModule::LegacyAsyncStorageModule(std::shared_ptr<react::CallInvoker> jsInvoker)
    : TurboModule(kModuleName, jsInvoker) {
  Store::shared().setInvoker(jsInvoker);

  // multiGet(keys, callback(errors, [[key, value]]))
  methodMap_["multiGet"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    auto keys = strings(rt, arg(args, count, 0));
    auto cb = callbackArg(rt, args, count, 1);
    jsi::Runtime* r = &rt;
    Store::shared().get(kLegacyDb, keys, [r, cb, keys](const std::string& error, std::vector<std::optional<std::string>> values) {
      if (!cb) return;
      if (!error.empty()) cb->call(*r, errorList(*r, error), jsi::Value::null());
      else cb->call(*r, jsi::Value::null(), pairsArray(*r, keys, values));
    });
    return jsi::Value::undefined();
  }};
  methodMap_["multiSet"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    std::vector<Entry> entries;
    for (auto& [k, v] : pairs(rt, arg(args, count, 0))) entries.emplace_back(k, v);
    Store::shared().set(kLegacyDb, std::move(entries), callbackDone(&rt, callbackArg(rt, args, count, 1), true));
    return jsi::Value::undefined();
  }};
  methodMap_["multiRemove"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    Store::shared().remove(kLegacyDb, strings(rt, arg(args, count, 0)), callbackDone(&rt, callbackArg(rt, args, count, 1), true));
    return jsi::Value::undefined();
  }};
  methodMap_["multiMerge"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    Store::shared().merge(kLegacyDb, pairs(rt, arg(args, count, 0)), callbackDone(&rt, callbackArg(rt, args, count, 1), true));
    return jsi::Value::undefined();
  }};
  methodMap_["getAllKeys"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    auto cb = callbackArg(rt, args, count, 0);
    jsi::Runtime* r = &rt;
    Store::shared().keys(kLegacyDb, [r, cb](const std::string& error, std::vector<std::string> keys) {
      if (!cb) return;
      if (!error.empty()) cb->call(*r, errorObject(*r, error), jsi::Value::null());
      else cb->call(*r, jsi::Value::null(), keysArray(*r, keys));
    });
    return jsi::Value::undefined();
  }};
  methodMap_["clear"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t count) -> jsi::Value {
    Store::shared().clear(kLegacyDb, callbackDone(&rt, callbackArg(rt, args, count, 0), false));
    return jsi::Value::undefined();
  }};
}

} // namespace rnwebos
