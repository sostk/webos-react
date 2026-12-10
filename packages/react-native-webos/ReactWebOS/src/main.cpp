// react-native-webos host entry point.
//
//   rnwebos [--bundle index.hbc] [--module App] [--headless [--seconds N]]
//
// Launched by the webOS app manager it gets no arguments: the bundle is <app dir>/index.hbc and
// output goes to /tmp/<binary>.log.
#include "platform/CrashReport.h"
#include "CurlCookies.h"
#include "modules/IntlModule.h"
#include "modules/SQLiteModule.h"
#include "platform/ModuleLoader.h"
#include "modules/NetInfoModule.h"
#include "modules/UdpModule.h"
#include <react/renderer/scheduler/SurfaceDelegate.h>
#include <dirent.h>
#include <algorithm>
#include <atomic>
#include <fstream>
#include <cmath>
#include "LoggingMountingManager.h"
#include <optional>
#include <GLES2/gl2.h>
#include "platform/DevKeyFifo.h"
#include "platform/SDLWindow.h"
#include "modules/AlertModule.h"
#include "modules/DeviceInfoModule.h"
#include "modules/LunaServiceModule.h"
#include "render/AudioGuidance.h"
#include "modules/MediaPlayerModule.h"
#include "modules/LunaServiceModule.h"
#include <csignal>
#include "modules/WebOSModules.h"
#include "modules/FetchModule.h"
#include "modules/FileSystemModule.h"
#include "modules/AsyncStorageModule.h"
#include "render/GLMountingManager.h"
#include <jsi/instrumentation.h>
#include "text/FontManager.h"
#include "text/TextLayout.h"

#include <folly/dynamic.h>
#include <folly/json.h>
#include <glog/logging.h>
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/featureflags/ReactNativeFeatureFlagsDynamicProvider.h>
#include <react/http/IHttpClient.h>
#include <react/http/IWebSocketClient.h>
#include <react/logging/DefaultOnJsErrorHandler.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/renderer/animated/NativeAnimatedNodesManagerProvider.h>
#include <react/runtime/ReactHost.h>
#include <react/utils/ContextContainer.h>
#include <react/utils/RunLoopObserverManager.h>

#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <mutex>
#include <thread>

using namespace facebook::react;

namespace {

void consoleLog(const std::string& message, unsigned int level) {
  static const char* names[] = {"trace", "info", "warn", "error", "fatal"};
  std::printf("[js:%s] %s\n", names[level < 5 ? level : 1], message.c_str());
  std::fflush(stdout);
}

std::string exeDir() {
  char buf[4096];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) return ".";
  buf[n] = 0;
  std::string p(buf);
  return p.substr(0, p.rfind('/'));
}

struct Options {
  folly::dynamic launchParams = folly::dynamic::object(); // from the app manager (argv[1] JSON)
  std::string bundle;
  std::string module = "App";
  bool headless = false;
  int seconds = 10;
  bool appIdKnown = false;
};

Options parse(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
    if (!std::strcmp(argv[i], "--bundle")) o.bundle = next();
    else if (!std::strcmp(argv[i], "--module")) o.module = next();
    else if (!std::strcmp(argv[i], "--seconds")) o.seconds = std::atoi(next());
    else if (!std::strcmp(argv[i], "--headless")) o.headless = true;
    else if (argv[i][0] == '{') {
      // The webOS app manager launches native apps with one JSON argument:
      // {"event":"launch","appId":...,"parameters":{...},"interfaceVersion":2,...}
      try {
        auto launch = folly::parseJson(argv[i]);
        if (auto* p = launch.get_ptr("parameters"); p && p->isObject()) o.launchParams = *p;
        else if (launch.isObject() && !launch.count("event")) {
          // Older app managers (seen on webOS 1) pass the parameters themselves, plus "nid" (the
          // app id) and "launchHidden"
          if (auto* nid = launch.get_ptr("nid"); nid && nid->isString()) {
            rnwebos::setLaunchedAppId(nid->asString());
            o.appIdKnown = true;
          }
          launch.erase("nid");
          launch.erase("launchHidden");
          o.launchParams = launch;
        }
        if (auto* id = launch.get_ptr("appId"); id && id->isString()) {
          rnwebos::setLaunchedAppId(id->asString());
          o.appIdKnown = true;
        }
      } catch (...) {
      }
    }
  }
  if (o.bundle.empty()) o.bundle = exeDir() + "/index.hbc";
  if (!o.appIdKnown) {
    // Older app managers (webOS 1-4) leave appId out of the launch argument: take it from the
    // installed appinfo.json beside the executable
    if (FILE* f = std::fopen((exeDir() + "/appinfo.json").c_str(), "rb")) {
      std::string json;
      char buf[4096];
      for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) json.append(buf, n);
      std::fclose(f);
      try {
        auto info = folly::parseJson(json);
        if (auto* id = info.get_ptr("id"); id && id->isString()) rnwebos::setLaunchedAppId(id->asString());
      } catch (...) {
      }
    }
  }
  return o;
}

std::unique_ptr<ReactHost>* g_host = nullptr;

// requestAnimationFrame, once a display frame. React Native's (TimerManager) is setTimeout(0):
// a JS animation loop ran again as soon as the JS thread was free, every 2-3 ms, doing several
// times the work the screen shows. Here callbacks wait in JS until the UI loop's next frame, then
// all run with one timestamp, as in a browser; none while in the background. One frame is in
// flight at a time, and a frame starts at least kMinGapMs after the last one started on the JS
// thread (late frames don't bunch up), else on the 60 Hz grid. Installed over React Native's
// after its timers (bindings run after them).
std::atomic<bool> g_frameWanted{false}, g_frameInFlight{false};
std::atomic<double> g_frameRanMs{-1e9}; // when the last frame started on the JS thread
constexpr double kFrameMs = 1000.0 / 60, kMinGapMs = kFrameMs * 0.85;
double steadyMs() { return SDL_GetPerformanceCounter() * 1000.0 / SDL_GetPerformanceFrequency(); }
const char* kAnimationFrameJs = R"((function (g) {
  var queue = new Map(), next = 1;
  g.requestAnimationFrame = function requestAnimationFrame(callback) {
    if (typeof callback !== 'function') throw new TypeError('requestAnimationFrame: the callback must be a function');
    var id = next++;
    queue.set(id, callback);
    g.__rnwWantFrame();
    return id;
  };
  g.cancelAnimationFrame = function cancelAnimationFrame(id) { queue.delete(id); };
  g.__rnwRunFrame = function () {
    if (!queue.size) return;
    var callbacks = queue;
    queue = new Map();
    var now = g.performance.now();
    callbacks.forEach(function (callback) {
      try { callback(now); } catch (e) { setTimeout(function () { throw e; }, 0); }
    });
  };
})(globalThis);)";
void installAnimationFrames(facebook::jsi::Runtime& rt) {
  g_frameInFlight = false; // (a reload drops a frame posted to the old runtime)
  rt.global().setProperty(rt, "__rnwWantFrame", facebook::jsi::Function::createFromHostFunction(
      rt, facebook::jsi::PropNameID::forAscii(rt, "__rnwWantFrame"), 0,
      [](facebook::jsi::Runtime&, const facebook::jsi::Value&, const facebook::jsi::Value*, size_t) {
        g_frameWanted = true;
        return facebook::jsi::Value::undefined();
      }));
  rt.evaluateJavaScript(std::make_shared<facebook::jsi::StringBuffer>(kAnimationFrameJs), "rnwebos/animationFrames.js");
}
// When the next frame may start (steadyMs), given the 60 Hz grid.
double nextFrameDue(double gridMs) { return std::max(gridMs, g_frameRanMs.load() + kMinGapMs); }
// The UI loop, each pass: the JS queue's turn if a frame is wanted and due.
void runAnimationFrame(ReactHost& host, double nowMs, double& gridMs) {
  if (g_frameInFlight || nowMs < nextFrameDue(gridMs) || !g_frameWanted.exchange(false)) return;
  // the grid's next frame; less than a frame late, it is caught up (kMinGapMs keeps frames apart);
  // more (a stall, or frames not wanted for a while), it starts again from now
  gridMs += kFrameMs;
  if (gridMs < nowMs - kFrameMs || gridMs > nowMs + kFrameMs) gridMs = nowMs + kFrameMs;
  g_frameInFlight = true;
  host.runOnRuntimeScheduler([](facebook::jsi::Runtime& rt) {
    g_frameRanMs = steadyMs();
    g_frameInFlight = false; // (callbacks asking for the next frame may be served from now on)
    auto run = rt.global().getProperty(rt, "__rnwRunFrame");
    if (run.isObject() && run.asObject(rt).isFunction(rt)) run.asObject(rt).asFunction(rt).call(rt);
  }, SchedulerPriority::UserBlockingPriority); // ahead of ordinary JS work, as a browser's frame
}
float g_pointScale = 1.0f; // drawable pixels per layout point (the surface is 1920x1080 points)
bool g_restart = false; // the error screen's Restart: run again after the clean close

// A JS error reported to native (ExceptionsManager, or the C++ pipeline before JS is ready). A fatal
// one stops the app's JS: instead of a blank screen (or ending the process, as Android and iOS do)
// an error screen offers Restart (the app from the start) and Exit. The app reports errors with
// ErrorUtils.setGlobalHandler as on the other platforms; while the screen is up it has time to.
void onJsError(facebook::jsi::Runtime& runtime, const JsErrorHandler::ProcessedError& error);
rnwebos::DialogOverlay* g_dialog = nullptr; // owned by the GL mounting manager

folly::dynamic launchDevServer = folly::dynamic::object(); // launch params (devServer) for makeHost

// Work for the UI thread (surfaces start and stop there), run after each event pump.
std::mutex g_uiMutex;
std::vector<std::function<void()>> g_uiTasks;
void runOnUi(std::function<void()> task) {
  std::lock_guard lock(g_uiMutex);
  g_uiTasks.push_back(std::move(task));
}
void drainUiTasks() {
  std::vector<std::function<void()>> tasks;
  {
    std::lock_guard lock(g_uiMutex);
    tasks.swap(g_uiTasks);
  }
  for (auto& t : tasks) t();
}

// LogBox (development bundles): RN's LogBoxModule shows its inspector as a surface of its own (the
// "LogBox" app key) above the app, as Android does in a dialog. Here it is surface 11, painted
// after the app's and holding the remote's focus while it has any focusable view.
class LogBoxSurface : public SurfaceDelegate {
 public:
  static constexpr SurfaceId kSurfaceId = 11;
  std::function<void(const std::string& appKey)> start; // set once the host runs
  std::function<void()> stop;
  void createContentView(std::string appKey) override { appKey_ = std::move(appKey); }
  bool isContentViewReady() override { return !appKey_.empty(); }
  void destroyContentView() override {}
  void show() override {
    showing_ = true;
    if (start) runOnUi([this] { start(appKey_); });
  }
  void hide() override {
    showing_ = false;
    if (stop) runOnUi([this] { stop(); });
  }
  bool isShowing() override { return showing_; }

 private:
  std::string appKey_;
  std::atomic<bool> showing_{false};
};

std::unique_ptr<ReactHost> makeHost(std::shared_ptr<IMountingManager> mounting, std::shared_ptr<RunLoopObserverManager> runLoop,
                                    std::function<void()> onDefaultBack,
                                    std::shared_ptr<NativeAnimatedNodesManagerProvider> animated,
                                    std::shared_ptr<SurfaceDelegate> logBox) {
  auto context = std::make_shared<ContextContainer>();
  context->insert(HttpClientFactoryKey, getHttpClientFactory());
  context->insert(WebSocketClientFactoryKey, getWebSocketClientFactory());
  ReactInstanceConfig config{.appId = "org.reactnative.webos", .deviceName = "LG webOS TV"};
  config.enableDevMode = false;
  config.enableInspector = false;
  // Development: load JS from Metro on the developer's PC ("host:port" in <app>/devserver or
  // $RNW_DEV_SERVER). Falls back to the embedded index.hbc when Metro is unreachable.
  std::string dev = std::getenv("RNW_DEV_SERVER") ? std::getenv("RNW_DEV_SERVER") : "";
  // The devServer launch parameter (the CLI's dev mode) only for apps installed in Developer Mode
  // (/media/developer/apps): any app or service may launch an app with parameters, and a store
  // install (/media/cryptofs/apps) must not be pointed at JS from another machine.
  const bool developerInstall = exeDir().rfind("/media/developer/", 0) == 0;
  if (auto* d = launchDevServer.get_ptr("devServer"); dev.empty() && d && d->isString()) {
    if (developerInstall) dev = d->asString();
    else std::printf("[host] devServer launch parameter ignored: not a Developer Mode install\n");
  }
  if (dev.empty()) {
    if (FILE* f = std::fopen((exeDir() + "/devserver").c_str(), "r")) {
      char line[256] = {0};
      if (std::fgets(line, sizeof line, f)) dev = line;
      std::fclose(f);
      while (!dev.empty() && (dev.back() == '\n' || dev.back() == '\r' || dev.back() == ' ')) dev.pop_back();
    }
  }
  if (!dev.empty()) {
    auto colon = dev.rfind(':');
    config.enableDevMode = true;
    config.devServerHost = dev.substr(0, colon);
    if (colon != std::string::npos) config.devServerPort = uint32_t(std::atoi(dev.c_str() + colon + 1));
    std::printf("[host] dev mode: Metro at %s:%u\n", config.devServerHost.c_str(), config.devServerPort);
  }
  const bool devMode = config.enableDevMode;
  TurboModuleProviders modules{
      [onDefaultBack, devMode](const std::string& name, const std::shared_ptr<CallInvoker>& jsInvoker) -> std::shared_ptr<TurboModule> {
        if (name == rnwebos::PlatformConstantsModule::kModuleName)
          return std::make_shared<rnwebos::PlatformConstantsModule>(jsInvoker);
        if (name == rnwebos::DeviceInfoModule::kModuleName)
          return std::make_shared<rnwebos::DeviceInfoModule>(jsInvoker, 1920, 1080, g_pointScale);
        if (!devMode && name == rnwebos::DevSettingsStubModule::kModuleName)
          return std::make_shared<rnwebos::DevSettingsStubModule>(jsInvoker);
        if (name == rnwebos::WebOSAppModule::kModuleName)
          return std::make_shared<rnwebos::WebOSAppModule>(jsInvoker, onDefaultBack);
        if (name == rnwebos::AlertModule::kModuleName && g_dialog)
          return std::make_shared<rnwebos::AlertModule>(jsInvoker, *g_dialog);
        if (name == rnwebos::MediaPlayerModule::kModuleName)
          // each event carries when it arrived (ms since the epoch, like Date.now()): JS may get it late
          return std::make_shared<rnwebos::MediaPlayerModule>(jsInvoker, [](int slot, std::string json) {
            folly::dynamic event;
            try { event = folly::parseJson(json); } catch (...) { event = json; }
            if (g_host && *g_host)
              (*g_host)->emitDeviceEvent(folly::dynamic::array("webosMediaEvent", folly::dynamic::object("slot", slot)("event", event)
                  ("at", double(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()))));
          });
        if (name == rnwebos::FetchModule::kModuleName)
          return std::make_shared<rnwebos::FetchModule>(jsInvoker, [](const rnwebos::HttpStream::Event& e) {
            using Event = rnwebos::HttpStream::Event;
            folly::dynamic o = folly::dynamic::object("id", e.id)(
                "type", e.type == Event::Response ? "response" : e.type == Event::Data ? "data" : "end");
            if (e.type == Event::Response) {
              folly::dynamic headers = folly::dynamic::array();
              for (auto& [k, v] : e.headers) {
                headers.push_back(k);
                headers.push_back(v);
              }
              o["status"] = e.status;
              o["statusText"] = e.statusText;
              o["url"] = e.url;
              o["redirected"] = e.redirected;
              o["headers"] = std::move(headers);
            } else if (e.type == Event::End) {
              o["error"] = e.error;
            }
            if (g_host && *g_host) (*g_host)->emitDeviceEvent(folly::dynamic::array("webosFetch", std::move(o)));
          });
        if (name == rnwebos::FileSystemModule::kModuleName)
          return std::make_shared<rnwebos::FileSystemModule>(jsInvoker, exeDir(), [](const rnwebos::FileTransfer::Event& e) {
            folly::dynamic o = folly::dynamic::object("id", e.id)("done", e.done)("bytes", double(e.bytes))("total", double(e.total));
            if (e.done) {
              folly::dynamic headers = folly::dynamic::array();
              for (auto& [k, v] : e.headers) {
                headers.push_back(k);
                headers.push_back(v);
              }
              o["error"] = e.error;
              o["cancelled"] = e.cancelled;
              o["status"] = e.status;
              o["headers"] = std::move(headers);
              o["body"] = e.body;
            }
            if (g_host && *g_host) (*g_host)->emitDeviceEvent(folly::dynamic::array("webosFileTransfer", std::move(o)));
          });
        if (name == rnwebos::AsyncStorageModule::kModuleName)
          return std::make_shared<rnwebos::AsyncStorageModule>(jsInvoker);
        if (name == rnwebos::LegacyAsyncStorageModule::kModuleName)
          return std::make_shared<rnwebos::LegacyAsyncStorageModule>(jsInvoker);
        if (name == rnwebos::IntlModule::kModuleName)
          return std::make_shared<rnwebos::IntlModule>(jsInvoker);
        if (name == rnwebos::kSQLiteModuleName)
          return rnwebos::createSQLiteModule(jsInvoker);
        if (name == rnwebos::NetInfoModule::kModuleName)
          return std::make_shared<rnwebos::NetInfoModule>(jsInvoker, [](std::string json) {
            if (g_host && *g_host)
              (*g_host)->emitDeviceEvent(folly::dynamic::array("netInfo.networkStatusDidChange", folly::parseJson(json)));
          });
        if (name == rnwebos::UdpModule::kModuleName)
          return std::make_shared<rnwebos::UdpModule>(jsInvoker, [](folly::dynamic e) {
            if (g_host && *g_host) (*g_host)->emitDeviceEvent(folly::dynamic::array("webosUdp", std::move(e)));
          });
        if (name == rnwebos::LunaServiceModule::kModuleName)
          return std::make_shared<rnwebos::LunaServiceModule>(jsInvoker, [](std::string event, std::string json) {
            if (g_host && *g_host) (*g_host)->emitDeviceEvent(folly::dynamic::array(event, folly::parseJson(json)));
          });
        return nullptr;
      }};
  // then the app's own native modules (lib/modules/*.so, react-native-webos/sdk); the runtime's win a
  // name clash
  rnwebos::loadNativeModuleLibraries(exeDir());
  modules.push_back([](const std::string& name, const std::shared_ptr<CallInvoker>& jsInvoker) {
    return rnwebos::createLoadedNativeModule(name, jsInvoker);
  });
  return std::make_unique<ReactHost>(config, std::move(mounting), std::move(runLoop),
                                     context, onJsError, consoleLog, nullptr, modules, std::move(logBox),
                                     std::move(animated), installAnimationFrames);
}

} // namespace

namespace {
void onJsError(facebook::jsi::Runtime& runtime, const JsErrorHandler::ProcessedError& error) {
  getDefaultOnJsErrorFunc()(runtime, error); // the log
  if (!error.isFatal || !g_dialog) return;
  static std::atomic<bool> shown{false};
  if (shown.exchange(true)) return; // the first fatal error is the one to show
  rnwebos::DialogSpec spec;
  spec.title = "Something went wrong";
  std::string message = error.message.size() > 300 ? error.message.substr(0, 300) + "…" : error.message;
  spec.message = "The app stopped because of an error.\n\n" + message;
#ifdef RNW_DEV_TOOLS
  int shownFrames = 0;
  for (const auto& f : error.stack) { // development builds: where it happened
    if (shownFrames++ == 4) break;
    std::string file = f.file.value_or("");
    if (auto slash = file.rfind('/'); slash != std::string::npos) file = file.substr(slash + 1);
    if (auto q = file.find('?'); q != std::string::npos) file = file.substr(0, q);
    spec.message += "\n  at " + f.methodName + " (" + file + (f.lineNumber ? ":" + std::to_string(*f.lineNumber) : "") + ")";
  }
#endif
  spec.buttons = {"Exit", "Restart"};
  spec.cancelIndex = 0; // BACK exits
  std::printf("[error] fatal JS error: error screen shown\n");
  g_dialog->request(spec, [](int index, const std::string&) {
    g_restart = index == 1;
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    SDL_PushEvent(&quit);
  });
}

// Restart: the same executable and arguments in this process, after the clean close. Descriptors
// are closed first so the compositor, the bus and the media services see the old run end.
[[noreturn]] void restartSelf(char** argv) {
  std::printf("[lifecycle] restarting\n");
  std::fflush(stdout);
  std::fflush(stderr);
  std::vector<int> fds;
  if (DIR* d = opendir("/proc/self/fd")) {
    while (dirent* e = readdir(d)) {
      int fd = std::atoi(e->d_name);
      if (fd > 2 && e->d_name[0] != '.') fds.push_back(fd);
    }
    closedir(d);
  }
  for (int fd : fds) close(fd);
  execv("/proc/self/exe", argv);
  std::fprintf(stderr, "[lifecycle] restart failed: %s\n", std::strerror(errno));
  std::_Exit(1);
}
} // namespace

int main(int argc, char** argv) {
  Options opt = parse(argc, argv);
  launchDevServer = opt.launchParams;
  rnwebos::setLaunchParamsJson(folly::toJson(opt.launchParams));
  // A write to a closed socket must fail, not end the app (SIGPIPE's default action).
  std::signal(SIGPIPE, SIG_IGN);
  std::string logPath;
  if (!isatty(STDOUT_FILENO)) {
    // One log per app: each app's jail runs as its own user, so a file another app created
    // (a shared /tmp/rnwebos.log) cannot be opened, and fclose(NULL) ended the app unseen.
    const std::string& id = rnwebos::launchedAppId();
    std::string log = "/tmp/" + (id.empty() ? std::string(std::strrchr(argv[0], '/') ? std::strrchr(argv[0], '/') + 1 : argv[0]) : id) + ".log";
    // Both in append mode: one opened "w" writes at its own offset, over the other's lines.
    if (FILE* f = std::fopen(log.c_str(), "w")) {
      std::fclose(f);
      std::freopen(log.c_str(), "a", stdout);
      std::freopen(log.c_str(), "a", stderr);
      setvbuf(stdout, nullptr, _IOLBF, 0);
      setvbuf(stderr, nullptr, _IOLBF, 0); // freopen leaves it fully buffered: errors came out only at exit
      logPath = log;
    }
  }
  rnwebos::installCrashHandler(rnwebos::launchedAppId(), logPath);
  google::InitGoogleLogging(argv[0]);
  rnwebos::FontManager::shared().setAppDir(exeDir());
  FLAGS_logtostderr = true;
  folly::dynamic flags = folly::dynamic::object("enableBridgelessArchitecture", true)("cxxNativeAnimatedEnabled", true);
  ReactNativeFeatureFlags::override(std::make_unique<ReactNativeFeatureFlagsDynamicProvider>(flags));

  std::unique_ptr<ReactHost> host;
  g_host = &host;
  auto reportMount = [&host](SurfaceId sid) {
    if (host) host->runOnScheduler([sid](Scheduler& s) { s.reportMount(sid); });
  };

  rnwebos::SDLWindow window;
  std::shared_ptr<rnwebos::GLMountingManager> gl;
  std::shared_ptr<IMountingManager> mounting;
  if (opt.headless) {
    mounting = std::make_shared<rnwebos::LoggingMountingManager>(reportMount);
  } else {
    if (!window.create("React Native")) return 1;
    g_pointScale = window.height() / 1080.0f;
    gl = std::make_shared<rnwebos::GLMountingManager>(reportMount);
    if (!gl->initGL()) return 1;
    gl->images().setAppDir(exeDir());
    gl->lottie().setAppDir(exeDir());
    gl->webviews().setAppDir(exeDir());
    gl->svg().setAppDir(exeDir());
    g_dialog = &gl->dialog();
    mounting = gl;
  }

  auto t0 = std::chrono::steady_clock::now();
  // BackHandler.exitApp() (BACK not consumed by JS): leave the app, as webOS apps do at their root.
  // Fabric's event beat: queued UI events (focus, click, layout...) reach JS when the run loop ticks.
  auto runLoop = std::make_shared<RunLoopObserverManager>();
  // Native-driver Animated (RN's C++ implementation): while animations run, the UI loop calls the
  // animation frame callback; values reach views through synchronouslyUpdateViewOnUIThread.
  std::mutex animMutex;
  std::function<void()> animFrame;
  auto animated = std::make_shared<NativeAnimatedNodesManagerProvider>(
      [&](std::function<void()>&& onRender, bool) { std::lock_guard l(animMutex); animFrame = std::move(onRender); },
      [&](bool) { std::lock_guard l(animMutex); animFrame = nullptr; });
  auto logBox = std::make_shared<LogBoxSurface>();
  host = makeHost(mounting, runLoop, [] {
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    SDL_PushEvent(&quit);
  }, animated, opt.headless ? std::shared_ptr<SurfaceDelegate>() : std::shared_ptr<SurfaceDelegate>(logBox));
  // sourcePath "index" = the Metro entry (index.bundle) in dev mode; ignored for embedded bundles.
  if (!host->loadScript(opt.bundle, "index")) {
    std::fprintf(stderr, "[host] failed to load %s\n", opt.bundle.c_str());
    return 1;
  }
  std::printf("[host] bundle %s loaded in %lld ms\n", opt.bundle.c_str(),
              (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count());

  // The app's registration with the application manager (registerApp). LG's SDL makes one and
  // only raises the window on a relaunch, dropping its parameters. The manager sends its messages
  // to the latest registration only, so once ours is made (after the first frame) it does SDL's
  // part too: "relaunch" (the app opened again while running: a deep link from the launcher,
  // voice search, another app; needs "handlesRelaunch": true) raises the window and passes the
  // parameters to JS ('webosRelaunch': Linking's 'url', react-native-webos addRelaunchListener);
  // "close" quits (SDL_QUIT). Measured on the webOS 6 VM.
  // Older app managers (webOS 3 and before) have no registerApp: the call fails (no "event") and
  // the native app's registration there is registerNativeApp, with the same messages.
  static std::function<void(const char*)> subscribeTo;
  subscribeTo = [](const char* method) {
    std::string uri = std::string("luna://com.webos.applicationManager/") + method;
    rnwebos::lunaSubscribe(uri, "{}", [method](std::string reply) {
      try {
        auto msg = folly::parseJson(reply);
        if (!msg.count("event") && !msg.count("message") && msg.getDefault("returnValue", true) == false) {
          std::printf("[lifecycle] %s: %s\n", method, reply.c_str());
          // only where the method doesn't exist (not when the manager is restarting, say)
          if (!std::strcmp(method, "registerApp") &&
              msg.getDefault("errorText", "").asString().find("Unknown method") != std::string::npos)
            subscribeTo("registerNativeApp");
          return;
        }
        // registerNativeApp names it "message" (webOS 1-3: {"message":"relaunch","parameters":...})
        std::string event = msg.getDefault("event", msg.getDefault("message", "")).asString();
        if (event == "close") { // what LG's SDL turns into SDL_QUIT when it holds the registration
          std::printf("[lifecycle] close requested\n");
          SDL_Event quit{};
          quit.type = SDL_QUIT;
          SDL_PushEvent(&quit);
          return;
        }
        if (event == "registered") {
          std::printf("[lifecycle] registered (%s)\n", method);
          return;
        }
        if (event != "relaunch") {
          std::printf("[lifecycle] app manager: %s\n", reply.c_str());
          return;
        }
        folly::dynamic params = msg.getDefault("parameters", folly::dynamic::object());
        if (params.isObject()) // what the older managers add to the app's own parameters
          for (const char* key : {"nid", "launchHidden", "@system_native_app"}) params.erase(key);
        std::printf("[lifecycle] relaunch %s\n", folly::toJson(params).c_str());
      rnwebos::SDLWindow::requestRaise();
        if (g_host && *g_host)
          (*g_host)->emitDeviceEvent(folly::dynamic::array("webosRelaunch",
              folly::dynamic::object("parameters", params)("reason", msg.getDefault("reason", nullptr))));
      } catch (...) {
      }
    });
  };
  auto subscribeRelaunch = [] { subscribeTo("registerApp"); };

  // The TV's memory level: normal, medium, low, critical (memchute on webOS 4+, SAM before), from
  // getCurrentMemState (webOS 3+) or the bus signal /com/webos/memory thresholdChanged (webOS 1-2). Above normal the image texture budget shrinks;
  // on entering low or critical JS gets RN's 'memoryWarning' (AppState) and Hermes collects.
  // Every change is 'webosMemoryLevel' {level, previous} (react-native-webos addMemoryLevelListener).
  // On a TV the memory manager closes background apps at low and the foreground app past critical.
  auto subscribeMemory = [] {
    static std::mutex m;
    static std::string level = "normal";
    auto apply = [](const std::string& next) {
      static const std::vector<std::string> names = {"normal", "medium", "low", "critical"};
      auto rank = [](const std::string& l) {
        auto it = std::find(names.begin(), names.end(), l);
        return it == names.end() ? (l == "reboot" ? 3 : -1) : int(it - names.begin());
      };
      int r = rank(next);
      if (r < 0) return;
      std::string previous;
      {
        std::lock_guard lock(m);
        if (next == level) return;
        previous = level;
        level = next;
      }
      std::printf("[memory] %s -> %s\n", previous.c_str(), next.c_str());
      rnwebos::GLMountingManager::setMemoryPressure(r);
      if (!g_host || !*g_host) return;
      (*g_host)->emitDeviceEvent(folly::dynamic::array("webosMemoryLevel",
          folly::dynamic::object("level", next)("previous", previous)));
      if (r >= 2 && rank(previous) < 2) {
        (*g_host)->emitDeviceEvent(folly::dynamic::array("memoryWarning"));
        (*g_host)->runOnRuntimeScheduler([](facebook::jsi::Runtime& rt) {
          rt.instrumentation().collectGarbage("memory warning");
        });
      }
    };
    // the level now and then every 2 s (webOS 3+); where the method is unknown (webOS 1-2), the
    // signal. Not the signal everywhere: on webOS 26 (Beanjar) an app's addmatch for it crashes
    // ls-hubd, taking the bus, the app manager and the app down with it.
    static std::function<void()> poll;
    poll = [apply] {
      rnwebos::lunaCall("luna://com.webos.memorymanager/getCurrentMemState", "{}", [apply](std::string reply) {
        static bool first = true;
        try {
          auto msg = folly::parseJson(reply);
          if (auto* c = msg.get_ptr("currentLevel"); c && c->isString()) {
            if (first) std::printf("[memory] level %s, %lld MB usable\n", c->asString().c_str(),
                                   (long long)msg.getDefault("usable", -1).asInt());
            first = false;
            apply(c->asString());
            std::thread([] {
              std::this_thread::sleep_for(std::chrono::seconds(2));
              poll();
            }).detach();
            return;
          }
          if (!first) return; // the manager restarting: no more polls
          first = false;
          if (msg.getDefault("errorText", "").asString().find("Unknown method") == std::string::npos &&
              msg.getDefault("errorText", "").asString().find("does not exist") == std::string::npos) {
            std::printf("[memory] getCurrentMemState: %s\n", reply.c_str());
            return;
          }
          rnwebos::lunaSubscribe("luna://com.palm.bus/signal/addmatch",
                                 R"({"category":"/com/webos/memory","method":"thresholdChanged"})", [apply](std::string r) {
            try {
              auto m = folly::parseJson(r);
              if (auto* cur = m.get_ptr("current"); cur && cur->isString()) apply(cur->asString());
            } catch (...) {
            }
          });
        } catch (...) {
        }
      });
    };
    poll();
  };

  // Layout in RN points: 1920x1080 at scale 1 on a 1080p drawable.
  const float scale = g_pointScale;
  LayoutConstraints constraints{.minimumSize = {1920, 1080}, .maximumSize = {1920, 1080}};
  LayoutContext layoutContext{.pointScaleFactor = scale};
  // launch parameters (deep links, devServer...) reach the app as initialProps.launchParams
  host->startSurface(1, opt.module, folly::dynamic::object("launchParams", opt.launchParams), constraints, layoutContext);
  logBox->start = [&host, constraints, layoutContext](const std::string& appKey) {
    if (!host->isSurfaceRunning(LogBoxSurface::kSurfaceId))
      host->startSurface(LogBoxSurface::kSurfaceId, appKey, folly::dynamic::object(), constraints, layoutContext);
  };
  logBox->stop = [&host] {
    if (host->isSurfaceRunning(LogBoxSurface::kSurfaceId)) host->stopSurface(LogBoxSurface::kSurfaceId);
  };

  if (opt.headless) {
    std::this_thread::sleep_for(std::chrono::seconds(opt.seconds));
  } else {
    bool dirty = true;
    int frames = 0;
    // Keys to JS as react-native-tvos sends them ('onHWKeyEvent' {eventType, eventKeyAction:
    // 0 down / 1 up}; react-native-webos's useTVEventHandler/TVEventHandler): the media, colour,
    // channel and Info keys, and the arrows and OK after focus has handled them. Not while a
    // TextInput is edited or an Alert is open; BACK stays BackHandler's.
    auto tvEventType = [](uint32_t code) -> const char* {
      switch (code) {
        case 37: return "left";
        case 38: return "up";
        case 39: return "right";
        case 40: return "down";
        case 13: return "select";
        case 415: return "play";
        case 19: return "pause";
        case 179: return "playPause";
        case 413: return "stop";
        case 412: return "rewind";
        case 417: return "fastForward";
        case 176: return "next";
        case 177: return "previous";
        case 403: return "red";
        case 404: return "green";
        case 405: return "yellow";
        case 406: return "blue";
        case 427: return "channelUp";
        case 428: return "channelDown";
        case 457: return "info";
        default: return nullptr;
      }
    };
    // Stuck keys. A key held while the window loses focus (a system dialog, the Home launcher,
    // another app) gets its key-up delivered to whoever has focus by then, never to us; and a
    // key-up that arrives while an Alert or a TextInput edit owns the remote used to be dropped
    // although JS had seen the down (OK on a TextInput: `select` down, no up). JS hold logic
    // (useTVEventHandler "held" flags, fast-forward while held) then stays held for good.
    // So: `heldKeys` are the keys down since this window last had focus, `jsHeldKeys` those
    // whose down JS got. Every up JS waits for is sent, whoever owns the remote; on blur or
    // background each one still held gets a synthesized up; repeats and ups of keys pressed
    // before focus was lost are stale and ignored (a key still held must be pressed again).
    std::set<uint32_t> heldKeys, jsHeldKeys;
    auto emitTVEvent = [&](uint32_t code, const rnwebos::RemoteKey& k) {
      if (const char* type = tvEventType(code)) {
        if (k.pressed) jsHeldKeys.insert(code);
        else if (!jsHeldKeys.erase(code)) return; // JS never saw it go down (or already got the up)
        host->emitDeviceEvent(folly::dynamic::array("onHWKeyEvent", folly::dynamic::object("eventType", type)
            ("eventKeyAction", k.pressed ? 0 : 1)("keyCode", code)("repeat", k.repeat)));
      }
    };
    auto releaseHeldKeys = [&](const char* why) {
      for (uint32_t code : std::set<uint32_t>(jsHeldKeys)) {
        std::printf("[key] %u released (%s)\n", code, why);
        rnwebos::RemoteKey up{code, 0, false, false};
        up.webCode = true;
        emitTVEvent(code, up);
      }
      jsHeldKeys.clear();
      heldKeys.clear();
      gl->focus().forgetPress();
      SDL_SetModState(KMOD_NONE); // a Shift/Ctrl held across it would stick the same way
    };
    bool pointerShown = false; // the pointer is on screen (the TV's reports, else it moved since an arrow hid it)
    auto onKey = [&](const rnwebos::RemoteKey& k) {
      // LG's SDL reports the pointer appearing and going as scancodes 484/485 (webOS 3+)
      if (!k.webCode && (k.webosCode == 484 || k.webosCode == 485)) {
        if (k.pressed) pointerShown = k.webosCode == 484;
        return;
      }
      const uint32_t code = rnwebos::webKeyCode(k); // the web key code (37 left ... 461 BACK, 415 Play)
      std::printf("[key] code=%u sym=%d -> %u %s%s\n", k.webosCode, k.sym, code, k.pressed ? "down" : "up",
                  k.repeat ? " repeat" : "");
      if (code) {
        if (k.pressed && !k.repeat) heldKeys.insert(code);
        else if (!(k.pressed ? heldKeys.count(code) : heldKeys.erase(code))) {
          std::printf("[key] %u ignored: %s of a key pressed before focus was lost\n", code, k.pressed ? "repeat" : "up");
          return;
        }
      }
      // an arrow hides the Magic Remote's pointer, as everywhere else on the TV (moving it shows it again)
      if (k.pressed && code >= 37 && code <= 40 && pointerShown) {
        pointerShown = false;
        rnwebos::SDLWindow::hideCursor();
      }
      if (code == 13 && !k.pressed) gl->focus().pressOut(); // ends a press that OK started, if any
      if (!k.pressed && jsHeldKeys.count(code)) { // the up JS waits for, whoever owns the remote now
        emitTVEvent(code, k);
        return;
      }
      if (gl->dialog().isOpen()) { // a modal Alert owns the remote
        if (!k.pressed || (k.repeat && code != 8)) return; // held keys repeat only backspace
        if (gl->dialog().onKey(code)) dirty = true;
        return;
      }
      using D = rnwebos::FocusDirection;
      auto& focus = gl->focus();
      // While a TextInput is being edited the keyboard panel owns the remote: backspace edits,
      // Enter/OK submits (or starts a new line: submitBehavior), BACK ends editing.
      if (gl->isEditing()) {
        if (!k.pressed) return;
        // the caret: the keyboard panel's cursor keys and a USB keyboard's (Shift selects)
        using M = rnwebos::CaretMove;
        std::optional<M> move = code == 37 ? M::Left : code == 39 ? M::Right : code == 38 ? M::Up
            : code == 40 ? M::Down : code == 36 ? M::Home : code == 35 ? M::End
            : (k.ctrl && code == 65) ? M::All : std::optional<M>();
        if (move) { gl->moveCaret(*move, k.shift); return; }
        if (code == 46) gl->deleteForward();
        else if (code == 8) gl->backspace();
        else if (code == 13) { if (!k.repeat) gl->enter(); }
        else if (code == 461 && !k.repeat) gl->endEditing(false);
        return;
      }
      if (k.pressed) {
        switch (code) {
          // a focused <WebView> moves in its page first; at the page's edge focus leaves it
          case 37: case 38: case 39: case 40: {
            const int dir = code == 38 ? 0 : code == 40 ? 1 : code == 37 ? 2 : 3;
            if (gl->webArrow(dir)) break;
            const auto before = focus.focused();
            focus.move(code == 38 ? D::Up : code == 40 ? D::Down : code == 37 ? D::Left : D::Right);
            if (focus.focused() != before) gl->webEntered(dir);
            break;
          }
          case 13:
            if (!k.repeat && !gl->webActivate() && !gl->beginEditingFocused()) { focus.pressIn(); focus.activate(); }
            break;
          case 461: // a shown <Modal> gets onRequestClose; else BackHandler
            if (!k.repeat && !gl->requestCloseModal()) host->emitDeviceEvent(folly::dynamic::array("hardwareBackPress"));
            return;
          default: break;
        }
      }
      emitTVEvent(code, k);
    };
    // Magic Remote: hovering focuses (LG convention), click = OK on what is under the pointer,
    // wheel scrolls the ScrollView under the pointer. Window pixels -> RN points via scale.
    auto onPointer = [&](const rnwebos::PointerEvent& p) {
      if (p.kind == rnwebos::PointerEvent::Kind::Move) pointerShown = true;
      if (gl->dialog().isOpen()) { // modal: the pointer chooses among its buttons (OK is a click then)
        using K = rnwebos::PointerEvent::Kind;
        if ((p.kind == K::Move || p.kind == K::Up) && gl->dialog().onPointer(p.x / scale, p.y / scale, p.kind == K::Up))
          dirty = true;
        return;
      }
      Point pt{p.x / scale, p.y / scale + gl->pan()}; // the UI may be panned up above the keyboard
      switch (p.kind) {
        case rnwebos::PointerEvent::Kind::Move:
          gl->focus().focusAt(pt);
          gl->webPointer(pt, 2); // a page's hover
          break;
        case rnwebos::PointerEvent::Kind::Down: break;
        case rnwebos::PointerEvent::Kind::Up:
          if (gl->isEditing() && gl->placeCaretAt(pt)) break; // a click in the edited field: the caret goes there
          if (gl->webPointer(pt, 0)) break;                     // a click in a page
          // a click: on a TextInput it opens the keyboard, as OK does; else a whole press
          if (gl->focus().focusAt(pt) && !gl->beginEditingFocused()) {
            gl->focus().pressIn();
            gl->focus().pressOut();
            gl->focus().activate();
          }
          break;
        case rnwebos::PointerEvent::Kind::Wheel:
          if (!gl->webPointer(pt, 1, p.wheel * 120)) gl->scrollAt(pt, p.wheel * 120);
          break;
      }
    };
    gl->setKeyboardHandler([&window](bool show) { window.showKeyboard(show); });
    // Audio Guidance (render/AudioGuidance.h): the TV's setting followed, the focused view spoken
    // by its TTS (clear: a new focus interrupts the last one, as in LG's own apps)
    static std::atomic<bool> guidance{false};
    rnwebos::lunaSubscribe("luna://com.webos.settingsservice/getSystemSettings",
                           R"({"category":"option","keys":["audioGuidance"],"subscribe":true})", [](std::string r) {
      try {
        auto m = folly::parseJson(r);
        auto* st = m.get_ptr("settings");
        auto* a = st ? st->get_ptr("audioGuidance") : nullptr;
        if (!a || !a->isString()) return;
        bool on = a->asString() == "on";
        if (on) { // the TV's menu language, for role and state words (it may have changed since)
          std::string ui;
          try {
            std::ifstream f("/var/luna/preferences/localeInfo");
            std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            ui = folly::parseJson(json)["localeInfo"]["locales"]["UI"].asString();
          } catch (...) {
          }
          rnwebos::setSpeechLanguage(ui);
        }
        if (guidance.exchange(on) != on) std::printf("[a11y] audio guidance %s\n", on ? "on" : "off");
      } catch (...) {
      }
    });
    static std::atomic<bool> noTts{false}; // webOS 1 has the setting but no TTS service
    gl->setSpeaker([](const std::string& text, bool interrupt) {
      if (!guidance || noTts) return;
      std::printf("[a11y] speak%s: %s\n", interrupt ? "" : " (queued)", text.c_str());
      rnwebos::lunaCall("luna://com.webos.service.tts/speak", folly::toJson(folly::dynamic::object("text", text)("clear", interrupt)),
                        [](std::string r) {
        if (r.find("\"returnValue\":false") == std::string::npos) return;
        bool missing = r.find("Service does not exist") != std::string::npos;
        if (!missing || !noTts.exchange(true)) std::printf("[a11y] tts: %s%s\n", r.c_str(), missing ? " (not speaking again)" : "");
      });
    }, [] { return guidance && !noTts; });
    gl->dialog().setKeyboardHandler([&window](bool show) { window.showKeyboard(show); });
    // AppState: 'active' / 'background' (appStateDidChange) and focus/blur (appStateFocusChange)
    window.setLifecycleHandler([&dirty, &releaseHeldKeys](rnwebos::SDLWindow::Lifecycle event) {
      using L = rnwebos::SDLWindow::Lifecycle;
      if (event == L::Blur) releaseHeldKeys("focus lost");
      if (event == L::Background) releaseHeldKeys("background");
      if (event == L::Foreground) dirty = true; // draw what changed while hidden
      if (!g_host || !*g_host) return;
      if (event == L::Background || event == L::Foreground) {
        const char* state = event == L::Background ? "background" : "active";
        if (std::strcmp(state, rnwebos::appState()) == 0) return; // the first foreground pair
        rnwebos::setAppState(state);
        std::printf("[lifecycle] %s\n", state);
        if (event == L::Background) rnwebos::cookies::save(); // in case the TV ends the app now
        (*g_host)->emitDeviceEvent(folly::dynamic::array("appStateDidChange", folly::dynamic::object("app_state", state)));
      } else {
        (*g_host)->emitDeviceEvent(folly::dynamic::array("appStateFocusChange", event == L::Focus));
      }
    });
    // RN's Keyboard module (keyboardWillShow ... keyboardDidHide, as on Android/iOS). The panel's
    // frame is fixed: the full width, from y 620 (the pan logic's panel top) to the bottom.
    window.setKeyboardEventHandler([&](rnwebos::SDLWindow::KeyboardEvent ev) {
      using E = rnwebos::SDLWindow::KeyboardEvent;
      if (!g_host || !*g_host) return;
      const bool showing = ev == E::WillShow || ev == E::DidShow;
      auto frame = [](bool up) {
        return folly::dynamic::object("screenX", 0)("screenY", up ? 620 : 1080)("width", 1920)("height", up ? 460 : 0);
      };
      const char* name = ev == E::WillShow ? "keyboardWillShow" : ev == E::DidShow ? "keyboardDidShow"
                       : ev == E::WillHide ? "keyboardWillHide" : "keyboardDidHide";
      std::printf("[keyboard] %s\n", name);
      (*g_host)->emitDeviceEvent(folly::dynamic::array(name, folly::dynamic::object
          ("startCoordinates", frame(!showing))("endCoordinates", frame(showing))
          ("duration", ev == E::WillShow || ev == E::WillHide ? 250 : 0)("easing", "keyboard")("isEventFromThisApp", true)));
    });
    window.setKeyboardClosedHandler([&] { // as BACK: the edit ends, a prompt keeps its dialog
      if (gl->dialog().isEditing()) gl->dialog().keyboardClosed();
      else if (gl->isEditing()) gl->endEditing(false);
      dirty = true;
    });
    auto onText = [&](const std::string& t) {
      if (gl->dialog().onText(t)) dirty = true; // a prompt's field
      else gl->insertText(t);
    };
    // Frame statistics: a [perf] line every 5 s while frames are drawn (dev builds). render = CPU
    // time building the frame (GL calls queued), swap = eglSwapBuffers (waits for the GPU and vsync).
    struct Perf {
      int n = 0, presented = 0;
      double render = 0, renderMax = 0, swap = 0, swapMax = 0, damage = 0;
      Uint32 since = 0;
      void frame(double r, double s, bool shown, float damaged) {
        n++; render += r; swap += s;
        if (shown) { presented++; damage += damaged; }
        renderMax = std::max(renderMax, r); swapMax = std::max(swapMax, s);
      }
      void report(Uint32 now, rnwebos::GLMountingManager& g) {
        if (!since) since = now;
        if (now - since < 5000) return;
        if (n > 0) {
          long rssPages = 0;
          if (FILE* f = std::fopen("/proc/self/statm", "r")) { long size; if (std::fscanf(f, "%ld %ld", &size, &rssPages) != 2) rssPages = 0; std::fclose(f); }
          std::printf("[perf] %d frames in %.1f s (%d presented, %.0f%% of the screen drawn each): render %.1f ms avg %.1f max, swap %.1f avg %.1f max, text layout %.1f ms/frame (%ld calls), %d views culled | rss %ld MB, images %zu (%zu MB, %zu loading), glyph atlas %.0f%% (%d resets)\n",
                      n, (now - since) / 1000.0, presented, presented ? damage * 100 / presented : 0.0, render / n, renderMax, swap / n, swapMax,
                      rnwebos::g_layoutStats.ms / n, rnwebos::g_layoutStats.calls / n,
                      g.culledLastFrame(),
                      rssPages * 4 / 1024, g.images().count(), g.images().bytes() >> 20, g.images().loading(),
                      g.painter().atlasFill() * 100, g.painter().atlasResets());
          std::fflush(stdout);
        }
        *this = Perf{};
        rnwebos::g_layoutStats = {};
        since = now;
      }
    } perf;
#ifdef RNW_DEV_TOOLS
    bool showFps = false; // dev builds: on unless RNW_HIDE_FPS
    Uint32 fpsSince = 0;
    int fpsFrames = 0;
    double fpsMs = 0;
    std::string fpsShown;
#endif
    rnwebos::DevKeyFifo devKeys;
    devKeys.open("/tmp/" + std::string(std::strrchr(argv[0], '/') ? std::strrchr(argv[0], '/') + 1 : argv[0]) + "-dev/keys");
#ifdef RNW_DEV_TOOLS
    { // partial-redraw debugging: RNW_FULL_REDRAW / RNW_SHOW_DAMAGE / RNW_PRESERVED_WINDOW, or files of those names next to the key FIFO
      std::string devDir = "/tmp/" + std::string(std::strrchr(argv[0], '/') ? std::strrchr(argv[0], '/') + 1 : argv[0]) + "-dev/";
      auto flag = [&](const char* name) { return std::getenv(name) || access((devDir + name).c_str(), F_OK) == 0; };
      if (flag("RNW_FULL_REDRAW")) { gl->painter().setFullRedraw(true); std::printf("[gl] full redraws (RNW_FULL_REDRAW)\n"); }
      showFps = !flag("RNW_HIDE_FPS");
      // Draw the damage straight into a preserved window instead of the retained texture. Less CPU
      // and 8 MB less, but more GPU on the C1's Mali-G51 (the driver reloads the whole last frame).
      if (flag("RNW_PRESERVED_WINDOW") && window.preserveContent(true)) gl->painter().setWindowPreserved(true);
      if (flag("RNW_SHOW_DAMAGE")) { gl->painter().setShowDamage(true); std::printf("[gl] damage outlined (RNW_SHOW_DAMAGE)\n"); }
    }
#endif
    bool hidden = false; // in the background: nothing drawn (or polled for) until the app is back
    double nextFrameMs = 0;  // when JS's next animation frame is due (runAnimationFrame)
    auto nowMs = steadyMs;
    // idle: wait for input up to 8 ms, or until JS's next animation frame is due
    auto waitMs = [&] {
      if (hidden) return 8;
      if (dirty) return 0;
      if (g_frameWanted && !g_frameInFlight) return std::clamp(int(std::ceil(nextFrameDue(nextFrameMs) - nowMs())), 0, 8);
      return 8;
    };
    while (window.pump(waitMs(), onKey, onPointer, onText)) {
      drainUiTasks();
      for (const auto& ev : devKeys.pollEvents()) { // injected input, in order (dev builds)
        using K = rnwebos::PointerEvent::Kind;
        switch (ev.kind) {
          case 'k': {
            using F = rnwebos::DevKeyFifo;
            rnwebos::RemoteKey key{ev.code & 0xffffff, 0, true, (ev.code & F::kRepeatFlag) != 0,
                                   (ev.code & F::kShiftFlag) != 0, (ev.code & F::kCtrlFlag) != 0, true};
            if (!(ev.code & F::kReleaseOnly)) onKey(key);
            key.pressed = false;
            if (!(ev.code & F::kPressOnly)) onKey(key);
            break;
          }
          case 't': onText(ev.text); break;
          default:
            onPointer({ev.kind == 'm' ? K::Move : ev.kind == 'd' ? K::Down : ev.kind == 'u' ? K::Up : K::Wheel, ev.x, ev.y, ev.wheel});
        }
      }
      runLoop->onRender();
      if (!hidden && host) runAnimationFrame(*host, nowMs(), nextFrameMs);
      dirty |= gl->drainPending();
      bool animating = gl->tick(SDL_GetTicks() / 1000.0);
      std::function<void()> frame;
      {
        std::lock_guard l(animMutex);
        frame = animFrame;
      }
      if (frame) {
        frame();
        animating = true;
      }
      dirty |= animating;
#ifdef RNW_DEV_TOOLS
      // Frame-rate counter (top right): frames put on screen in the last second and their average
      // CPU time. Updated once a second; the frame that only redraws it isn't counted.
      bool fpsOnly = false;
      if (showFps) {
        Uint32 now = SDL_GetTicks();
        if (!fpsSince) fpsSince = now;
        if (now - fpsSince >= 1000) {
          char t[64];
          if (fpsFrames) std::snprintf(t, sizeof t, "%d fps  %.1f ms", int(fpsFrames * 1000 / (now - fpsSince)), fpsMs / fpsFrames);
          else std::snprintf(t, sizeof t, "0 fps (idle)");
          fpsFrames = 0;
          fpsMs = 0;
          fpsSince = now;
          if (t != fpsShown) {
            fpsShown = t;
            gl->setFpsText(t);
            fpsOnly = !dirty;
            dirty = true;
          }
        }
      }
#endif
      hidden = std::strcmp(rnwebos::appState(), "background") == 0;
      if (dirty && !hidden) {
        uint64_t t0 = SDL_GetPerformanceCounter();
        bool changed = gl->render(window.width(), window.height(), scale);
        uint64_t t1 = SDL_GetPerformanceCounter();
        if (changed) { // else the screen already shows this frame
          if (gl->hasVideo()) window.clearOpaqueRegion(); // let the video plane show through
          window.swap();
        }
        uint64_t t2 = SDL_GetPerformanceCounter();
        perf.frame(double(t1 - t0) * 1000 / SDL_GetPerformanceFrequency(), double(t2 - t1) * 1000 / SDL_GetPerformanceFrequency(),
                   changed, gl->painter().lastDamage());
#ifdef RNW_DEV_TOOLS
        if (changed && !fpsOnly) { fpsFrames++; fpsMs += double(t1 - t0) * 1000 / SDL_GetPerformanceFrequency(); }
#endif
        dirty = false;
        if (++frames == 1) {
          std::printf("[host] first frame\n");
          subscribeRelaunch();
          subscribeMemory();
        }
      }
#ifdef RNW_DEV_TOOLS
      perf.report(SDL_GetTicks(), *gl);
#endif
    }
  }
  std::printf("[lifecycle] closing\n");
  logBox->start = nullptr;
  logBox->stop = nullptr;
  rnwebos::releaseAllMedia(); // media first, SDL last
  host->stopAllSurfaces();
  host.reset();
  if (!opt.headless) window.destroy();
  if (g_restart) restartSelf(argv);
  return 0;
}
