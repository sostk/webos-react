// @react-native-community/netinfo on webOS: its native module (RNCNetInfo) from the connection
// manager (luna://com.webos.service.connectionmanager/getStatus, subscribed for the app's life).
//   type          'ethernet' (wired), 'wifi', 'cellular' (wan), or 'none'
//   isInternetReachable  the manager's own check (onInternet / isInternetConnectionAvailable), so
//                 the library makes no reachability requests of its own (useNativeReachability)
//   details       ipAddress, subnet, isConnectionExpensive; wifi: ssid (strength, bssid... null)
// getCurrentState('wifi' | 'ethernet') answers for that interface. Changes arrive as the
// 'netInfo.networkStatusDidChange' event.
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include <memory>
#include <string>

namespace rnwebos {

class NetInfoModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "RNCNetInfo";
  // emit: the new state (JSON) for the change event, from a bus thread
  NetInfoModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, std::function<void(std::string)> emit);
  std::shared_ptr<facebook::react::CallInvoker> invoker_; // for replies that arrive on a bus thread
};

} // namespace rnwebos
