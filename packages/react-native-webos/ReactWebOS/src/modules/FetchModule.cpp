#include "FetchModule.h"
#include <jsi/jsi.h>

namespace rnwebos {

using namespace facebook;
using react::TurboModule;

static int idArg(const jsi::Value* a, size_t n) { return n > 0 && a[0].isNumber() ? int(a[0].getNumber()) : -1; }

FetchModule::FetchModule(std::shared_ptr<react::CallInvoker> jsInvoker, Emit emit)
    : TurboModule(kModuleName, std::move(jsInvoker)), emit_(std::move(emit)) {
  methodMap_["start"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
    if (n < 2 || !a[0].isNumber() || !a[1].isObject()) throw jsi::JSError(rt, "start(id, options, body)");
    jsi::Object o = a[1].getObject(rt);
    auto str = [&](const char* name) {
      jsi::Value v = o.getProperty(rt, name);
      return v.isString() ? v.getString(rt).utf8(rt) : std::string();
    };
    HttpStream::Request r;
    r.id = idArg(a, n);
    r.url = str("url");
    r.method = str("method");
    r.redirect = str("redirect");
    r.credentials = str("credentials");
    jsi::Value headers = o.getProperty(rt, "headers");
    if (headers.isObject() && headers.getObject(rt).isArray(rt)) {
      jsi::Array list = headers.getObject(rt).getArray(rt);
      for (size_t i = 0, size = list.size(rt); i < size; ++i) r.headers.push_back(list.getValueAtIndex(rt, i).toString(rt).utf8(rt));
    }
    if (n > 2 && a[2].isObject() && a[2].getObject(rt).isArrayBuffer(rt)) {
      auto body = a[2].getObject(rt).getArrayBuffer(rt);
      r.body.assign(reinterpret_cast<const char*>(body.data(rt)), body.size(rt));
    }
    HttpStream::start(std::move(r), static_cast<FetchModule&>(tm).emit_);
    return jsi::Value::undefined();
  }};
  methodMap_["cancel"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    HttpStream::cancel(idArg(a, n));
    return jsi::Value::undefined();
  }};
  methodMap_["available"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    return jsi::Value(double(HttpStream::available(idArg(a, n))));
  }};
  methodMap_["take"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    if (n < 2 || !a[1].isObject() || !a[1].getObject(rt).isArrayBuffer(rt)) throw jsi::JSError(rt, "take(id, arrayBuffer)");
    auto out = a[1].getObject(rt).getArrayBuffer(rt);
    return jsi::Value(double(HttpStream::take(idArg(a, n), out.data(rt), out.size(rt))));
  }};
}

} // namespace rnwebos
