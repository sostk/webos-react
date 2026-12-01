// react-native-webos host entry point.
//   rnwebos [--bundle path/to/index.bundle] [--module App] [--seconds N]
#include "LoggingMountingManager.h"

#include <folly/dynamic.h>
#include <glog/logging.h>
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/featureflags/ReactNativeFeatureFlagsDynamicProvider.h>
#include <react/http/IHttpClient.h>
#include <react/http/IWebSocketClient.h>
#include <react/logging/DefaultOnJsErrorHandler.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/runtime/ReactHost.h>
#include <react/threading/MessageQueueThreadImpl.h>
#include <react/utils/ContextContainer.h>
#include <react/utils/RunLoopObserverManager.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

using namespace facebook::react;

namespace {

void consoleLog(const std::string& message, unsigned int level) {
  static const char* names[] = {"trace", "info", "warn", "error", "fatal"};
  std::printf("[js:%s] %s\n", names[level < 5 ? level : 1], message.c_str());
  std::fflush(stdout);
}

} // namespace

int main(int argc, char** argv) {
  std::string bundle = "index.bundle", module = "App";
  int seconds = 10;
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--bundle")) bundle = argv[i + 1];
    else if (!std::strcmp(argv[i], "--module")) module = argv[i + 1];
    else if (!std::strcmp(argv[i], "--seconds")) seconds = std::atoi(argv[i + 1]);
  }
  google::InitGoogleLogging(argv[0]);
  FLAGS_logtostderr = true;
  folly::dynamic flags = folly::dynamic::object("enableBridgelessArchitecture", true)("cxxNativeAnimatedEnabled", true);
  ReactNativeFeatureFlags::override(std::make_unique<ReactNativeFeatureFlagsDynamicProvider>(flags));

  std::unique_ptr<ReactHost> host;
  auto mounting = std::make_shared<rnwebos::LoggingMountingManager>([&host](SurfaceId sid) {
    if (host) host->runOnScheduler([sid](Scheduler& s) { s.reportMount(sid); });
  });

  auto context = std::make_shared<ContextContainer>();
  context->insert(HttpClientFactoryKey, getHttpClientFactory());
  context->insert(WebSocketClientFactoryKey, getWebSocketClientFactory());

  ReactInstanceConfig config{.appId = "org.reactnative.webos", .deviceName = "LG webOS TV"};
  config.enableDevMode = false;
  config.enableInspector = false;

  auto t0 = std::chrono::steady_clock::now();
  host = std::make_unique<ReactHost>(config, mounting, std::make_shared<RunLoopObserverManager>(),
                                     context, getDefaultOnJsErrorFunc(), consoleLog);
  if (!host->loadScript(bundle, bundle)) {
    std::fprintf(stderr, "failed to load %s\n", bundle.c_str());
    return 1;
  }
  auto t1 = std::chrono::steady_clock::now();
  std::printf("[host] bundle loaded in %lld ms\n",
              (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());

  LayoutConstraints constraints{.minimumSize = {1920, 1080}, .maximumSize = {1920, 1080}};
  LayoutContext layoutContext{.pointScaleFactor = 1.0};
  host->startSurface(1, module, folly::dynamic::object(), constraints, layoutContext);

  std::this_thread::sleep_for(std::chrono::seconds(seconds));
  std::printf("[host] views alive: %zu\n", mounting->viewCount());
  host->stopAllSurfaces();
  return 0;
}
