// WebOSLuna TurboModule: the webOS service bus (luna-service2) from JavaScript.
//
//   const Luna = TurboModuleRegistry.get('WebOSLuna');
//   const info = await Luna.call('luna://com.webos.service.tv.systemproperty/getSystemInfo', {keys: ['modelName']});
//   const token = Luna.subscribe(uri, params);   // replies: DeviceEventEmitter 'webosLunaReply' {token, payload}
//   Luna.cancel(token);
//
// The process registers as an anonymous LS2 client (the app id name is already held by the app's
// own registration; see Native Jelly's measurements). What it may call is decided by the role file
// appinstalld generates for the app.
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include <memory>

namespace rnwebos {

class LunaBus;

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
