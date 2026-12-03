// WebOSHelloNative: a native module built apart from the runtime (see ../CMakeLists.txt).
//   const Hello = TurboModuleRegistry.get('WebOSHelloNative');
//   Hello.add(2, 3)            // 5
//   Hello.hostname()           // the TV's hostname, from the C library
//   Hello.later(ms, callback)  // calls back on the JS thread after ms, with the elapsed ms
//   Hello.install()            // defines global.helloNative, a JSI host object: helloNative.square(n)
#include <react-native-webos/NativeModule.h>

#include <unistd.h>

#include <chrono>
#include <thread>

using namespace facebook;
using facebook::react::TurboModule;

namespace {

class Counter : public jsi::HostObject {
 public:
  jsi::Value get(jsi::Runtime& rt, const jsi::PropNameID& name) override {
    if (name.utf8(rt) == "square")
      return jsi::Function::createFromHostFunction(rt, name, 1,
          [](jsi::Runtime&, const jsi::Value&, const jsi::Value* a, size_t n) -> jsi::Value {
            double x = n ? a[0].asNumber() : 0;
            return jsi::Value(x * x);
          });
    if (name.utf8(rt) == "kind") return jsi::String::createFromAscii(rt, "jsi host object");
    return jsi::Value::undefined();
  }
};

class HelloNative : public TurboModule {
 public:
  std::shared_ptr<react::CallInvoker> invoker() const { return jsInvoker_; } // JS-thread work from elsewhere
  explicit HelloNative(std::shared_ptr<react::CallInvoker> jsInvoker) : TurboModule("WebOSHelloNative", jsInvoker) {
    methodMap_["add"] = MethodMetadata{2, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
      if (n < 2) throw std::invalid_argument("add(a, b)");
      return jsi::Value(a[0].asNumber() + a[1].asNumber());
    }};
    methodMap_["hostname"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
      char name[256] = {0};
      gethostname(name, sizeof name - 1);
      return jsi::String::createFromUtf8(rt, name);
    }};
    methodMap_["later"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
      if (n < 2) throw jsi::JSError(rt, "later(ms, callback)");
      int ms = int(a[0].asNumber());
      auto callback = std::make_shared<jsi::Function>(a[1].asObject(rt).asFunction(rt));
      auto invoker = static_cast<HelloNative&>(tm).invoker();
      auto start = std::chrono::steady_clock::now();
      std::thread([ms, callback, invoker, start] {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        invoker->invokeAsync([callback, start](jsi::Runtime& rt) {
          auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
          callback->call(rt, double(elapsed.count()));
        });
      }).detach();
      return jsi::Value::undefined();
    }};
    methodMap_["install"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
      rt.global().setProperty(rt, "helloNative", jsi::Object::createFromHostObject(rt, std::make_shared<Counter>()));
      return jsi::Value(true);
    }};
  }
};

} // namespace

RNW_NATIVE_MODULES({"WebOSHelloNative", [](std::shared_ptr<react::CallInvoker> jsInvoker) -> std::shared_ptr<TurboModule> {
  return std::make_shared<HelloNative>(jsInvoker);
}})
