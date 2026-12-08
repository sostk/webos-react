// WebOSFetch: requests whose response is read as it arrives (expo/fetch: compat/expo-modules/ExpoFetch.js).
//   start(id, {url, method, headers: ["Name: value"], redirect}, body: ArrayBuffer | null)   cancel(id)
//   available(id) -> bytes to take     take(id, arrayBuffer) -> bytes taken
//   events: DeviceEventEmitter 'webosFetch' {id, type: 'response', status, statusText, url, redirected,
//     headers: [name, value, ...]}, {id, type: 'data'}, {id, type: 'end', error} (platform/HttpStream.h)
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include "../platform/HttpStream.h"

namespace rnwebos {

class FetchModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSFetch";
  using Emit = std::function<void(const HttpStream::Event&)>;
  FetchModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, Emit emit);

 private:
  Emit emit_;
};

} // namespace rnwebos
