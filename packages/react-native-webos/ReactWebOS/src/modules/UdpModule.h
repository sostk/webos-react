// Datagram (UDP) sockets for apps: the native side of react-native-webos's dgram (Node's dgram API;
// also what react-native-udp's createSocket gives on webOS). Used for LAN discovery (a server's
// answer to a broadcast) and Wake-on-LAN.
//   create(type 'udp4' | 'udp6') -> id
//   bind(id, port, address, reuseAddr) -> {address, port, family}; datagrams then arrive as the
//     'webosUdp' event {id, data (base64), address, port, family}, an error as {id, error}
//   send(id, data (base64), port, address)   (binds to a free port first if not bound)
//   setBroadcast(id, on), setTTL(id, ttl), setMulticastTTL(id, ttl), addMembership(id, group, iface),
//   dropMembership(id, group, iface), close(id)
// Errors are thrown (EADDRINUSE, ENOTFOUND for a host name that doesn't resolve...).
#pragma once
#include <ReactCommon/TurboModule.h>
#include <folly/dynamic.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace rnwebos {

class UdpModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSUdp";
  using Emit = std::function<void(folly::dynamic)>; // from a socket's reading thread
  UdpModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, Emit emit);
  ~UdpModule() override;

  struct Socket;

 private:
  using Args = const facebook::jsi::Value*;
  static std::shared_ptr<Socket> socketOf(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  static facebook::jsi::Value create(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  static facebook::jsi::Value bind(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  static facebook::jsi::Value send(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  template <int Level, int Name, bool Boolean>
  static facebook::jsi::Value option(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  template <bool Add>
  static facebook::jsi::Value membership(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  static facebook::jsi::Value closeMethod(facebook::jsi::Runtime&, facebook::react::TurboModule&, Args, size_t);
  std::shared_ptr<Socket> find(int id);
  folly::dynamic startReading(Socket& s); // (bound): its address
  void close(int id);

  std::mutex mutex_;
  std::map<int, std::shared_ptr<Socket>> sockets_;
  int next_ = 1;
  Emit emit_;
};

} // namespace rnwebos
