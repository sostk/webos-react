#include "UdpModule.h"
#include <jsi/JSIDynamic.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <thread>
#include <vector>

namespace rnwebos {

namespace jsi = facebook::jsi;
namespace react = facebook::react;

struct UdpModule::Socket {
  int id = 0, fd = -1, family = AF_INET;
  bool bound = false;
  std::shared_ptr<std::atomic<bool>> closing = std::make_shared<std::atomic<bool>>(false);
};

namespace {

const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string toBase64(const uint8_t* p, size_t n) {
  std::string out;
  out.reserve((n + 2) / 3 * 4);
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = uint32_t(p[i]) << 16 | (i + 1 < n ? uint32_t(p[i + 1]) << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
    out += kB64[v >> 18 & 63];
    out += kB64[v >> 12 & 63];
    out += i + 1 < n ? kB64[v >> 6 & 63] : '=';
    out += i + 2 < n ? kB64[v & 63] : '=';
  }
  return out;
}

std::string fromBase64(const std::string& s) {
  std::string out;
  uint32_t acc = 0;
  int bits = 0;
  for (char c : s) {
    int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
          : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) continue;
    acc = acc << 6 | uint32_t(v);
    if ((bits += 6) >= 8) out.push_back(char(acc >> (bits -= 8) & 0xff));
  }
  return out;
}

// errno as Node names it ("EADDRINUSE: address already in use")
[[noreturn]] void fail(jsi::Runtime& rt, const char* what, int err) {
  const char* code = err == EADDRINUSE ? "EADDRINUSE" : err == EACCES ? "EACCES" : err == EADDRNOTAVAIL ? "EADDRNOTAVAIL"
                   : err == ENETUNREACH ? "ENETUNREACH" : err == EHOSTUNREACH ? "EHOSTUNREACH" : err == EMSGSIZE ? "EMSGSIZE"
                   : err == EINVAL ? "EINVAL" : "EIO";
  throw jsi::JSError(rt, std::string(code) + ": " + what + ": " + std::strerror(err));
}

// a host name or numeric address -> a socket address of the family ('' -> any)
bool resolve(const std::string& host, int port, int family, sockaddr_storage& out, socklen_t& len) {
  std::memset(&out, 0, sizeof out);
  if (host.empty()) {
    if (family == AF_INET6) {
      auto* a = reinterpret_cast<sockaddr_in6*>(&out);
      a->sin6_family = AF_INET6;
      a->sin6_addr = in6addr_any;
      a->sin6_port = htons(uint16_t(port));
      len = sizeof *a;
    } else {
      auto* a = reinterpret_cast<sockaddr_in*>(&out);
      a->sin_family = AF_INET;
      a->sin_addr.s_addr = htonl(INADDR_ANY);
      a->sin_port = htons(uint16_t(port));
      len = sizeof *a;
    }
    return true;
  }
  addrinfo hints{}, *res = nullptr;
  hints.ai_family = family;
  hints.ai_socktype = SOCK_DGRAM;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) return false;
  std::memcpy(&out, res->ai_addr, res->ai_addrlen);
  len = res->ai_addrlen;
  freeaddrinfo(res);
  return true;
}

folly::dynamic describe(const sockaddr_storage& a) {
  char host[INET6_ADDRSTRLEN] = "";
  int port = 0;
  if (a.ss_family == AF_INET6) {
    auto* s = reinterpret_cast<const sockaddr_in6*>(&a);
    inet_ntop(AF_INET6, &s->sin6_addr, host, sizeof host);
    port = ntohs(s->sin6_port);
  } else {
    auto* s = reinterpret_cast<const sockaddr_in*>(&a);
    inet_ntop(AF_INET, &s->sin_addr, host, sizeof host);
    port = ntohs(s->sin_port);
  }
  return folly::dynamic::object("address", host)("port", port)("family", a.ss_family == AF_INET6 ? "IPv6" : "IPv4");
}

// a bound socket's datagrams, until it is closed (the thread closes the descriptor)
void readLoop(int id, int fd, std::shared_ptr<std::atomic<bool>> closing, UdpModule::Emit emit) {
  std::vector<uint8_t> buf(65536);
  while (!*closing) {
    pollfd p{fd, POLLIN, 0};
    int r = poll(&p, 1, 250);
    if (r < 0 && errno != EINTR) break;
    if (r <= 0 || *closing) continue;
    sockaddr_storage from{};
    socklen_t len = sizeof from;
    ssize_t n = recvfrom(fd, buf.data(), buf.size(), 0, reinterpret_cast<sockaddr*>(&from), &len);
    if (n < 0) {
      if (errno == EINTR || errno == EAGAIN) continue;
      emit(folly::dynamic::object("id", id)("error", std::strerror(errno)));
      continue; // (an ICMP error for an earlier send: the socket still works)
    }
    folly::dynamic e = describe(from);
    e["id"] = id;
    e["data"] = toBase64(buf.data(), size_t(n));
    emit(std::move(e));
  }
  ::close(fd);
}

int intArg(const jsi::Value* a, size_t n, size_t i, int otherwise = 0) {
  return i < n && a[i].isNumber() ? int(a[i].asNumber()) : otherwise;
}
std::string stringArg(jsi::Runtime& rt, const jsi::Value* a, size_t n, size_t i) {
  return i < n && a[i].isString() ? a[i].getString(rt).utf8(rt) : std::string();
}

UdpModule& self(react::TurboModule& tm) { return static_cast<UdpModule&>(tm); }

} // namespace

std::shared_ptr<UdpModule::Socket> UdpModule::socketOf(jsi::Runtime& rt, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  auto s = self(tm).find(intArg(a, n, 0, -1));
  if (!s) throw jsi::JSError(rt, "ERR_SOCKET_DGRAM_NOT_RUNNING: the socket is closed");
  return s;
}

jsi::Value UdpModule::create(jsi::Runtime& rt, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  auto& m = self(tm);
  auto s = std::make_shared<Socket>();
  s->family = stringArg(rt, a, n, 0) == "udp6" ? AF_INET6 : AF_INET;
  s->fd = socket(s->family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (s->fd < 0) fail(rt, "socket", errno);
  std::lock_guard lock(m.mutex_);
  s->id = m.next_++;
  m.sockets_[s->id] = s;
  return s->id;
}

jsi::Value UdpModule::bind(jsi::Runtime& rt, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  auto s = socketOf(rt, tm, a, n);
  if (s->bound) throw jsi::JSError(rt, "ERR_SOCKET_ALREADY_BOUND: the socket is already bound");
  const bool reuse = n > 3 && a[3].isBool() && a[3].getBool();
  const std::string address = stringArg(rt, a, n, 2);
  sockaddr_storage at;
  socklen_t len;
  if (!resolve(address, intArg(a, n, 1), s->family, at, len)) throw jsi::JSError(rt, "ENOTFOUND: " + address);
  if (reuse) {
    int on = 1;
    setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  }
  if (::bind(s->fd, reinterpret_cast<sockaddr*>(&at), len) != 0) fail(rt, "bind", errno);
  return jsi::valueFromDynamic(rt, self(tm).startReading(*s));
}

jsi::Value UdpModule::send(jsi::Runtime& rt, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  auto s = socketOf(rt, tm, a, n);
  const std::string data = fromBase64(stringArg(rt, a, n, 1));
  std::string host = stringArg(rt, a, n, 3);
  if (host.empty()) host = s->family == AF_INET6 ? "::1" : "127.0.0.1"; // as Node: localhost
  sockaddr_storage to;
  socklen_t len;
  if (!resolve(host, intArg(a, n, 2), s->family, to, len)) throw jsi::JSError(rt, "ENOTFOUND: " + host);
  if (!s->bound) { // a free port, to hear the answers on
    sockaddr_storage any;
    socklen_t anyLen;
    resolve("", 0, s->family, any, anyLen);
    if (::bind(s->fd, reinterpret_cast<sockaddr*>(&any), anyLen) != 0) fail(rt, "bind", errno);
    self(tm).startReading(*s);
  }
  if (sendto(s->fd, data.data(), data.size(), 0, reinterpret_cast<sockaddr*>(&to), len) < 0) fail(rt, "send", errno);
  return jsi::Value::undefined();
}

template <int Level, int Name, bool Boolean>
jsi::Value UdpModule::option(jsi::Runtime& rt, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  auto s = socketOf(rt, tm, a, n);
  int v = Boolean ? (n > 1 && a[1].isBool() && a[1].getBool() ? 1 : 0) : intArg(a, n, 1, 64);
  int level = Level, name = Name;
  if (s->family == AF_INET6 && Level == IPPROTO_IP) { // the IPv6 equivalents
    level = IPPROTO_IPV6;
    name = Name == IP_TTL ? IPV6_UNICAST_HOPS : IPV6_MULTICAST_HOPS;
  }
  if (setsockopt(s->fd, level, name, &v, sizeof v) != 0) fail(rt, "setsockopt", errno);
  return jsi::Value::undefined();
}

template <bool Add>
jsi::Value UdpModule::membership(jsi::Runtime& rt, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  auto s = socketOf(rt, tm, a, n);
  const std::string group = stringArg(rt, a, n, 1), iface = stringArg(rt, a, n, 2);
  if (s->family == AF_INET6) {
    ipv6_mreq m{};
    if (inet_pton(AF_INET6, group.c_str(), &m.ipv6mr_multiaddr) != 1) throw jsi::JSError(rt, "EINVAL: " + group);
    if (setsockopt(s->fd, IPPROTO_IPV6, Add ? IPV6_ADD_MEMBERSHIP : IPV6_DROP_MEMBERSHIP, &m, sizeof m) != 0) fail(rt, "membership", errno);
  } else {
    ip_mreq m{};
    if (inet_pton(AF_INET, group.c_str(), &m.imr_multiaddr) != 1) throw jsi::JSError(rt, "EINVAL: " + group);
    m.imr_interface.s_addr = htonl(INADDR_ANY);
    if (!iface.empty() && inet_pton(AF_INET, iface.c_str(), &m.imr_interface) != 1) throw jsi::JSError(rt, "EINVAL: " + iface);
    if (setsockopt(s->fd, IPPROTO_IP, Add ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof m) != 0) fail(rt, "membership", errno);
  }
  return jsi::Value::undefined();
}

jsi::Value UdpModule::closeMethod(jsi::Runtime&, react::TurboModule& tm, const jsi::Value* a, size_t n) {
  self(tm).close(intArg(a, n, 0, -1));
  return jsi::Value::undefined();
}

UdpModule::UdpModule(std::shared_ptr<react::CallInvoker> jsInvoker, Emit emit)
    : TurboModule(kModuleName, jsInvoker), emit_(std::move(emit)) {
  methodMap_["create"] = MethodMetadata{1, create};
  methodMap_["bind"] = MethodMetadata{4, bind};
  methodMap_["send"] = MethodMetadata{4, send};
  methodMap_["setBroadcast"] = MethodMetadata{2, option<SOL_SOCKET, SO_BROADCAST, true>};
  methodMap_["setTTL"] = MethodMetadata{2, option<IPPROTO_IP, IP_TTL, false>};
  methodMap_["setMulticastTTL"] = MethodMetadata{2, option<IPPROTO_IP, IP_MULTICAST_TTL, false>};
  methodMap_["addMembership"] = MethodMetadata{3, membership<true>};
  methodMap_["dropMembership"] = MethodMetadata{3, membership<false>};
  methodMap_["close"] = MethodMetadata{1, closeMethod};
}

UdpModule::~UdpModule() {
  std::vector<int> ids;
  {
    std::lock_guard lock(mutex_);
    for (auto& [id, s] : sockets_) ids.push_back(id);
  }
  for (int id : ids) close(id);
}

std::shared_ptr<UdpModule::Socket> UdpModule::find(int id) {
  std::lock_guard lock(mutex_);
  auto it = sockets_.find(id);
  return it == sockets_.end() ? nullptr : it->second;
}

folly::dynamic UdpModule::startReading(Socket& s) {
  s.bound = true;
  sockaddr_storage at{};
  socklen_t len = sizeof at;
  getsockname(s.fd, reinterpret_cast<sockaddr*>(&at), &len);
  std::thread(readLoop, s.id, s.fd, s.closing, emit_).detach();
  return describe(at);
}

void UdpModule::close(int id) {
  std::shared_ptr<Socket> s;
  {
    std::lock_guard lock(mutex_);
    auto it = sockets_.find(id);
    if (it == sockets_.end()) return;
    s = it->second;
    sockets_.erase(it);
  }
  *s->closing = true;
  if (!s->bound) ::close(s->fd); // else its reading thread closes it
}

} // namespace rnwebos
