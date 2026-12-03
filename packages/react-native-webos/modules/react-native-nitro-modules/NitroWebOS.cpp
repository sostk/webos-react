// Nitro Modules on webOS: the platform parts Nitro's shared C++ core leaves to each platform
// (thread utilities, the logger) and the NitroModules TurboModule, whose install() puts
// global.NitroModulesProxy into the JS runtime. Built into libNitroModules.so, which Nitro libraries
// (libNitroMmkv.so, ...) link against: one HybridObjectRegistry for all of them.
#include <react-native-webos/NativeModule.h>

#include "CallInvokerDispatcher.hpp"
#include "Dispatcher.hpp"
#include "InstallNitro.hpp"
#include "NitroLogger.hpp"
#include "ThreadUtils.hpp"

#include <pthread.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cstdio>
#include <sstream>
#include <thread>

namespace margelo::nitro {

std::string ThreadUtils::getThreadName() {
  char name[32] = {};
  if (prctl(PR_GET_NAME, name, 0, 0, 0) == 0 && name[0]) return name;
  std::stringstream s;
  s << "Thread #" << std::this_thread::get_id();
  return s.str();
}

void ThreadUtils::setThreadName(const std::string& name) {
  prctl(PR_SET_NAME, name.substr(0, 15).c_str(), 0, 0, 0);
}

// the runtime's UI thread is the process's main thread (SDL's event loop); JS runs on its own
bool ThreadUtils::isUIThread() {
  return getpid() == pid_t(syscall(SYS_gettid));
}

std::shared_ptr<Dispatcher> ThreadUtils::createUIThreadDispatcher() {
  throw std::runtime_error("Nitro on webOS has no UI-thread Dispatcher (JS does not run on the UI thread)");
}

void Logger::nativeLog(LogLevel level, const char* tag, const std::string& message) {
  static const char* names[] = {"debug", "info", "warn", "error"};
  int i = int(level);
  std::printf("[nitro:%s] %s: %s\n", i >= 0 && i < 4 ? names[i] : "log", tag, message.c_str());
  std::fflush(stdout);
}

} // namespace margelo::nitro

namespace {

using namespace facebook;

class NitroModulesTurboModule : public react::TurboModule {
 public:
  explicit NitroModulesTurboModule(std::shared_ptr<react::CallInvoker> jsInvoker)
      : TurboModule("NitroModules", jsInvoker) {
    // install(): undefined, or the error message
    methodMap_["install"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value*, size_t) -> jsi::Value {
      auto& self = static_cast<NitroModulesTurboModule&>(tm);
      try {
        margelo::nitro::install(rt, std::make_shared<margelo::nitro::CallInvokerDispatcher>(self.jsInvoker_));
        return jsi::Value::undefined();
      } catch (const std::exception& e) {
        return jsi::String::createFromUtf8(rt, e.what());
      }
    }};
  }
};

} // namespace

RNW_NATIVE_MODULES({"NitroModules", [](std::shared_ptr<facebook::react::CallInvoker> jsInvoker)
                                        -> std::shared_ptr<facebook::react::TurboModule> {
  return std::make_shared<NitroModulesTurboModule>(jsInvoker);
}})
