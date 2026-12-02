#include "AlertModule.h"
#include <ReactCommon/CallInvoker.h>
#include <jsi/JSIDynamic.h>

using namespace facebook;

namespace rnwebos {

AlertModule::AlertModule(std::shared_ptr<react::CallInvoker> jsInvoker, DialogOverlay& overlay)
    : TurboModule(kModuleName, std::move(jsInvoker)), overlay_(overlay) {
  methodMap_["show"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
    auto& self = static_cast<AlertModule&>(tm);
    if (count < 1 || !args[0].isObject()) return jsi::Value::undefined();
    folly::dynamic a = jsi::dynamicFromValue(rt, args[0]);
    DialogSpec spec;
    auto str = [&](const char* k) { auto* v = a.get_ptr(k); return v && v->isString() ? v->asString() : std::string(); };
    spec.title = str("title");
    spec.message = str("message");
    if (auto* b = a.get_ptr("buttons"); b && b->isArray())
      for (const auto& t : *b) spec.buttons.push_back(t.isString() ? t.asString() : std::string("OK"));
    if (auto* c = a.get_ptr("cancelIndex"); c && c->isNumber()) spec.cancelIndex = int(c->asDouble());
    if (auto* d = a.get_ptr("destructive"); d && d->isArray())
      for (const auto& i : *d) if (i.isNumber()) spec.destructive.push_back(int(i.asDouble()));
    if (auto* c = a.get_ptr("cancelable"); c && c->isBool()) spec.cancelable = c->asBool();
    if (auto* c = a.get_ptr("prompt"); c && c->isBool()) spec.prompt = c->asBool();
    if (auto* c = a.get_ptr("secure"); c && c->isBool()) spec.secure = c->asBool();
    spec.text = str("defaultValue");
    std::shared_ptr<jsi::Function> cb;
    if (count > 1 && args[1].isObject() && args[1].getObject(rt).isFunction(rt))
      cb = std::make_shared<jsi::Function>(args[1].getObject(rt).getFunction(rt));
    auto invoker = self.jsInvoker_;
    self.overlay_.request(std::move(spec), [cb, invoker](int index, const std::string& text) {
      if (!cb) return;
      invoker->invokeAsync([cb, index, text](jsi::Runtime& rt) {
        cb->call(rt, jsi::Value(index), jsi::String::createFromUtf8(rt, text));
      });
    });
    return jsi::Value::undefined();
  }};
}

} // namespace rnwebos
