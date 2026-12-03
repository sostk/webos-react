// WebOSLuna TurboModule: the webOS service bus (luna-service2) from JavaScript.
//
//   const Luna = TurboModuleRegistry.get('WebOSLuna');
//   const info = await Luna.call('luna://com.webos.service.tv.systemproperty/getSystemInfo', {keys: ['modelName']});
//   const token = Luna.subscribe(uri, params);   // replies: DeviceEventEmitter 'webosLunaReply' {token, payload}
//   Luna.cancel(token);
//
// The process registers as an anonymous LS2 client (the app id name is already held by the app's
// own registration; see Native Jelly's measurements). What it may call is decided by the role file
// appinstalld generates for the app. DB8 (com.webos.service.db), which refuses anonymous clients,
// is called in the app's name through libhelpers instead.
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include <memory>

namespace rnwebos {

class LunaBus;

// One call from native code, on the bus the URI needs (DB8 in the app's name, as the module does).
// The reply (a JSON string) arrives on a bus thread; returns false if it could not be sent.
bool lunaCall(const std::string& uri, const std::string& payload, std::function<void(std::string)> reply);
// A subscription from native code, kept for the process's life (each reply to `reply`).
bool lunaSubscribe(const std::string& uri, const std::string& payload, std::function<void(std::string)> reply);

class LunaServiceModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSLuna";
  using EmitDeviceEvent = std::function<void(std::string name, std::string jsonPayload)>;
  LunaServiceModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, EmitDeviceEvent emit);

 private:
  std::shared_ptr<LunaBus> bus_;
  EmitDeviceEvent emit_;
};

} // namespace rnwebos
