#include "HttpsBridge.h"
#include "StreamUrls.h"
#include "../CurlApi.h"
#include "../CurlCookies.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace rnwebos::HttpsBridge {
namespace {

std::mutex g_mutex;
std::vector<std::string> g_urls; // /m/<index>
std::vector<std::pair<std::string, std::string>> g_texts; // /t/<index>.<ext>: text, ext
struct Relay {
  std::string url;
  std::vector<std::string> headers;
};
std::map<std::string, Relay> g_relays; // /l/<token>
std::map<std::string, std::vector<std::string>> g_headers; // /p/<token>/<scheme>/<host>/<path>: headers to add
int g_port = 0;

bool sendAll(int fd, const char* p, size_t n) {
  while (n > 0) {
    ssize_t w = ::send(fd, p, n, MSG_NOSIGNAL);
    if (w <= 0) return false;
    p += w;
    n -= size_t(w);
  }
  return true;
}

// Curl handles kept for the next request, with their open connections: a new TLS connection for each
// segment costs 0.1-0.2 s on a TV, and the player takes that for a slow network (a low quality).
std::vector<CURL*> g_idle;
constexpr size_t kMaxIdle = 4;

CURL* takeHandle(const CurlApi& api) {
  {
    std::lock_guard lock(g_mutex);
    if (!g_idle.empty()) {
      CURL* e = g_idle.back();
      g_idle.pop_back();
      return e;
    }
  }
  return api.easy_init();
}

void giveHandle(const CurlApi& api, CURL* e) {
  if (api.easy_reset) {
    api.easy_reset(e); // its options, not its connections
    std::lock_guard lock(g_mutex);
    if (g_idle.size() < kMaxIdle) {
      g_idle.push_back(e);
      return;
    }
  }
  api.easy_cleanup(e);
}

bool startsWithNoCase(const std::string& s, const char* prefix) {
  return strncasecmp(s.c_str(), prefix, std::strlen(prefix)) == 0;
}

struct Exchange {
  int fd = -1;
  bool head = false;            // HEAD request: no body to forward
  std::string status;           // last "HTTP/x y reason" seen (redirects reset it)
  std::vector<std::string> keep; // response headers passed to the player
  bool headSent = false;
  bool clientGone = false;
  // proxied: an HLS or DASH manifest is held back whole (its URLs are rewritten)
  bool proxy = false, manifest = false, looked = false;
  std::string held;

  int code() const {
    size_t space = status.find(' ');
    return space == std::string::npos ? 0 : std::atoi(status.c_str() + space);
  }

  bool sendHead() {
    if (headSent) return true;
    headSent = true;
    int code = 502;
    size_t space = status.find(' '); // "HTTP/1.1 200 OK", "HTTP/2 200"
    if (space != std::string::npos) code = std::atoi(status.c_str() + space);
    if (code < 100 || code > 599) code = 502;
    std::string h = "HTTP/1.1 " + std::to_string(code) + (code < 300 ? " OK" : " Error") + "\r\n";
    for (auto& k : keep) h += k + "\r\n";
    h += "Connection: close\r\n\r\n";
    return sendAll(fd, h.data(), h.size());
  }

  size_t length() const { // Content-Length, or "more"
    for (auto& k : keep)
      if (startsWithNoCase(k, "content-length:")) return std::strtoul(k.c_str() + 15, nullptr, 10);
    return size_t(-1);
  }

  bool flushHeld() {
    bool ok = sendHead() && sendAll(fd, held.data(), held.size());
    held.clear();
    if (!ok) clientGone = true;
    return ok;
  }

  static size_t onHeader(char* data, size_t size, size_t n, void* user) {
    auto* x = static_cast<Exchange*>(user);
    std::string line(data, size * n);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    if (startsWithNoCase(line, "HTTP/")) { // a new response (first, or after a redirect)
      x->status = line;
      x->keep.clear();
    } else if (startsWithNoCase(line, "content-length:") || startsWithNoCase(line, "content-range:") ||
               startsWithNoCase(line, "content-type:") || startsWithNoCase(line, "accept-ranges:") ||
               startsWithNoCase(line, "last-modified:") || startsWithNoCase(line, "etag:")) {
      x->keep.push_back(line);
    }
    return size * n;
  }

  static size_t onData(char* data, size_t size, size_t n, void* user) {
    auto* x = static_cast<Exchange*>(user);
    if (x->proxy && !x->looked) { // enough of it to tell?
      x->held.append(data, size * n);
      if (x->held.size() < 1024 && x->held.size() < x->length()) return size * n;
      x->looked = true;
      x->manifest = x->code() / 100 == 2 && (StreamUrls::isHls(x->held) || StreamUrls::isDash(x->held));
      return x->manifest || x->flushHeld() ? size * n : 0;
    }
    if (x->manifest) {
      constexpr size_t kMaxManifest = 32 << 20;
      if (x->held.size() > kMaxManifest) return 0;
      x->held.append(data, size * n);
      return size * n;
    }
    if (!x->sendHead() || !sendAll(x->fd, data, size * n)) {
      x->clientGone = true; // the player closed the connection (e.g. it seeks): stop the transfer
      return 0;
    }
    return size * n;
  }
};

// A licence request: the POST passed on with the relay's headers, the answer passed back.
void relay(int fd, const Relay& to, std::string& req) {
  size_t headEnd = req.find("\r\n\r\n");
  std::string head = req.substr(0, headEnd), body = req.substr(headEnd + 4);
  size_t length = 0;
  std::vector<std::string> pass = to.headers;
  auto given = [&](const std::string& line) {
    std::string name = line.substr(0, line.find(':') + 1);
    for (auto& h : to.headers)
      if (startsWithNoCase(h, name.c_str())) return true;
    return false;
  };
  bool expects = false;
  for (size_t at = head.find("\r\n"); at != std::string::npos; at = head.find("\r\n", at + 2)) {
    size_t end = head.find("\r\n", at + 2);
    std::string line = head.substr(at + 2, end == std::string::npos ? std::string::npos : end - at - 2);
    if (startsWithNoCase(line, "content-length:")) length = std::strtoul(line.c_str() + 15, nullptr, 10);
    else if (startsWithNoCase(line, "expect:")) expects = true;
    else if ((startsWithNoCase(line, "content-type:") || startsWithNoCase(line, "soapaction:")) && !given(line)) pass.push_back(line);
  }
  constexpr size_t kMaxBody = 4 << 20;
  if (length > kMaxBody) length = kMaxBody;
  if (expects) sendAll(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
  char buf[4096];
  while (body.size() < length) {
    ssize_t r = ::recv(fd, buf, sizeof buf, 0);
    if (r <= 0) break;
    body.append(buf, size_t(r));
  }
  const CurlApi& api = CurlApi::get();
  if (!api.ok) return;
  Exchange x;
  x.fd = fd;
  CURL* e = api.easy_init();
  curl_slist* list = api.slist_append(nullptr, "Expect:");
  for (auto& h : pass) list = api.slist_append(list, h.c_str());
  api.easy_setopt(e, CURLOPT_URL, to.url.c_str());
  api.easy_setopt(e, CURLOPT_POST, 1L);
  api.easy_setopt(e, CURLOPT_POSTFIELDS, body.data());
  api.easy_setopt(e, CURLOPT_POSTFIELDSIZE, long(body.size()));
  api.easy_setopt(e, CURLOPT_HTTPHEADER, list);
  api.easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
  api.easy_setopt(e, CURLOPT_USERAGENT, kUserAgent);
  api.easy_setopt(e, CURLOPT_CONNECTTIMEOUT, 30L);
  api.easy_setopt(e, CURLOPT_TIMEOUT, 60L);
  api.easy_setopt(e, CURLOPT_HEADERFUNCTION, &Exchange::onHeader);
  api.easy_setopt(e, CURLOPT_HEADERDATA, &x);
  api.easy_setopt(e, CURLOPT_WRITEFUNCTION, &Exchange::onData);
  api.easy_setopt(e, CURLOPT_WRITEDATA, &x);
  cookies::attach(e);
  CURLcode rc = api.easy_perform(e);
  cookies::changed();
  if (rc != CURLE_OK && !x.headSent) {
    x.status = "HTTP/1.1 502";
    x.keep = {"Content-Length: 0"};
  }
  x.sendHead();
  std::printf("[https-bridge] licence request, %zu bytes: %s\n", body.size(), rc == CURLE_OK ? x.status.c_str() : api.easy_strerror(rc));
  api.slist_free_all(list);
  api.easy_cleanup(e);
}

void serve(int fd) {
  // read the request head
  std::string req;
  char buf[2048];
  while (req.find("\r\n\r\n") == std::string::npos && req.size() < 16384) {
    ssize_t r = ::recv(fd, buf, sizeof buf, 0);
    if (r <= 0) break;
    req.append(buf, size_t(r));
  }
  std::string method = req.substr(0, req.find(' '));
  size_t p1 = req.find(' '), p2 = req.find(' ', p1 + 1);
  std::string path = p1 == std::string::npos || p2 == std::string::npos ? "" : req.substr(p1 + 1, p2 - p1 - 1);
  std::string range;
  for (size_t at = req.find("\r\n"); at != std::string::npos && at + 2 < req.size(); at = req.find("\r\n", at + 2)) {
    std::string line = req.substr(at + 2, req.find("\r\n", at + 2) - (at + 2));
    if (startsWithNoCase(line, "range:")) {
      range = line.substr(6);
      range.erase(0, range.find_first_not_of(' '));
      if (startsWithNoCase(range, "bytes=")) range = range.substr(6);
    }
  }
  std::string url;
  if (path.rfind("/m/", 0) == 0) {
    size_t i = std::strtoul(path.c_str() + 3, nullptr, 10);
    std::lock_guard lock(g_mutex);
    if (i < g_urls.size()) url = g_urls[i];
  }
  std::vector<std::string> headers;
  std::string prefix; // of proxied URLs
  bool manifestName = false;
  if (path.rfind("/p/", 0) == 0) {
    size_t end = path.find('/', 3);
    std::string token = path.substr(3, end == std::string::npos ? std::string::npos : end - 3);
    std::lock_guard lock(g_mutex);
    auto it = g_headers.find(token);
    if (it != g_headers.end() && end != std::string::npos) {
      url = StreamUrls::unproxied(path.substr(end + 1));
      headers = it->second;
      prefix = "http://127.0.0.1:" + std::to_string(g_port) + "/p/" + token + "/";
      std::string file = url.substr(0, url.find_first_of("?#"));
      for (const char* ext : {".m3u8", ".mpd"}) // a manifest is served whole
        if (file.size() > std::strlen(ext) && file.compare(file.size() - std::strlen(ext), std::string::npos, ext) == 0) manifestName = true;
      if (manifestName) range.clear();
    }
  }
  if (path.rfind("/l/", 0) == 0 && method == "POST" && req.find("\r\n\r\n") != std::string::npos) {
    Relay to;
    {
      std::lock_guard lock(g_mutex);
      auto it = g_relays.find(path.substr(3));
      if (it != g_relays.end()) to = it->second;
    }
    if (!to.url.empty()) {
      relay(fd, to, req);
      ::close(fd);
      return;
    }
  }
  if (path.rfind("/t/", 0) == 0 && (method == "GET" || method == "HEAD")) {
    size_t i = std::strtoul(path.c_str() + 3, nullptr, 10);
    std::string text, ext;
    bool found = false;
    {
      std::lock_guard lock(g_mutex);
      if ((found = i < g_texts.size())) std::tie(text, ext) = g_texts[i];
    }
    if (found) {
      std::string h = "HTTP/1.1 200 OK\r\nContent-Type: " +
                      std::string(ext == "mpd" ? "application/dash+xml" : "application/vnd.apple.mpegurl") +
                      "\r\nContent-Length: " + std::to_string(text.size()) + "\r\nConnection: close\r\n\r\n";
      if (sendAll(fd, h.data(), h.size()) && method == "GET") sendAll(fd, text.data(), text.size());
      std::printf("[https-bridge] %s %s: %zu bytes\n", method.c_str(), path.c_str(), text.size());
      ::close(fd);
      return;
    }
  }
  const CurlApi& api = CurlApi::get();
  if (url.empty() || !api.ok || (method != "GET" && method != "HEAD")) {
    const char* e = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    sendAll(fd, e, std::strlen(e));
    ::close(fd);
    return;
  }
  Exchange x;
  x.fd = fd;
  x.head = method == "HEAD";
  x.proxy = !prefix.empty() && !x.head;
  CURL* e = takeHandle(api);
  api.easy_setopt(e, CURLOPT_URL, url.c_str());
  api.easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
  api.easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
  api.easy_setopt(e, CURLOPT_USERAGENT, kUserAgent);
  api.easy_setopt(e, CURLOPT_CONNECTTIMEOUT, 30L);
  api.easy_setopt(e, CURLOPT_LOW_SPEED_LIMIT, 1L); // give up on a stalled server
  api.easy_setopt(e, CURLOPT_LOW_SPEED_TIME, 60L);
  if (!range.empty()) api.easy_setopt(e, CURLOPT_RANGE, range.c_str());
  curl_slist* list = nullptr;
  for (auto& h : headers) list = api.slist_append(list, h.c_str());
  if (list) api.easy_setopt(e, CURLOPT_HTTPHEADER, list);
  if (x.head) api.easy_setopt(e, CURLOPT_NOBODY, 1L);
  api.easy_setopt(e, CURLOPT_HEADERFUNCTION, &Exchange::onHeader);
  api.easy_setopt(e, CURLOPT_HEADERDATA, &x);
  api.easy_setopt(e, CURLOPT_WRITEFUNCTION, &Exchange::onData);
  api.easy_setopt(e, CURLOPT_WRITEDATA, &x);
  cookies::attach(e);
  CURLcode rc = api.easy_perform(e);
  cookies::changed();
  if (rc != CURLE_OK && !x.clientGone && !x.headSent) {
    std::printf("[https-bridge] %s: %s\n", url.c_str(), api.easy_strerror(rc));
    x.status = "HTTP/1.1 502";
    x.keep = {"Content-Length: 0"};
  }
  if (rc != CURLE_OK && x.manifest) {
    x.status = "HTTP/1.1 502";
    x.keep = {"Content-Length: 0"};
  } else if (!x.looked && !x.held.empty()) { // a short one
    x.manifest = x.code() / 100 == 2 && (StreamUrls::isHls(x.held) || StreamUrls::isDash(x.held));
    if (!x.manifest) x.flushHeld();
  }
  if (x.manifest && rc == CURLE_OK) {
    char* at = nullptr; // where it came from, after redirects
    api.easy_getinfo(e, CURLINFO_EFFECTIVE_URL, &at);
    std::string base = at && *at ? at : url;
    x.held = StreamUrls::isHls(x.held) ? StreamUrls::rewriteHls(x.held, base, prefix) : StreamUrls::rewriteDash(x.held, base, prefix);
    x.status = "HTTP/1.1 200";
    std::vector<std::string> keep;
    for (auto& k : x.keep)
      if (startsWithNoCase(k, "content-type:")) keep.push_back(k);
    keep.push_back("Content-Length: " + std::to_string(x.held.size()));
    x.keep = keep;
    x.flushHeld();
  }
  if (x.head && manifestName) { // the length it will have isn't known
    std::vector<std::string> keep;
    for (auto& k : x.keep)
      if (!startsWithNoCase(k, "content-length:")) keep.push_back(k);
    x.keep = keep;
  }
  x.sendHead(); // HEAD requests and empty bodies
  if (x.proxy && x.code() >= 400) // (not the URL: it may hold a token)
    std::printf("[https-bridge] proxied request: HTTP %d\n", x.code());
  ::close(fd);
  giveHandle(api, e);
  api.slist_free_all(list);
}

bool start() {
  int s = ::socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return false;
  int one = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = 0; // any free port
  socklen_t len = sizeof a;
  if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::listen(s, 16) != 0 ||
      ::getsockname(s, reinterpret_cast<sockaddr*>(&a), &len) != 0) {
    ::close(s);
    return false;
  }
  g_port = ntohs(a.sin_port);
  std::thread([s, one] {
    for (;;) {
      int c = ::accept(s, nullptr, nullptr);
      if (c < 0) continue;
      setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); // the head and the first data at once
      std::thread(serve, c).detach(); // one per connection: the player opens a new one to seek
    }
  }).detach();
  std::printf("[https-bridge] listening on 127.0.0.1:%d\n", g_port);
  return true;
}

} // namespace

static bool started() {
  static bool ok = start();
  return ok;
}

std::string localUrl(const std::string& httpsUrl) {
  if (!started()) return {};
  std::lock_guard lock(g_mutex);
  size_t i = 0;
  while (i < g_urls.size() && g_urls[i] != httpsUrl) ++i;
  if (i == g_urls.size()) g_urls.push_back(httpsUrl);
  return "http://127.0.0.1:" + std::to_string(g_port) + "/m/" + std::to_string(i);
}

std::string textUrl(const std::string& text, const std::string& ext) {
  if (!started()) return {};
  std::lock_guard lock(g_mutex);
  std::pair<std::string, std::string> entry{text, ext == "mpd" ? "mpd" : "m3u8"};
  size_t i = 0;
  while (i < g_texts.size() && g_texts[i] != entry) ++i;
  if (i == g_texts.size()) g_texts.push_back(entry);
  return "http://127.0.0.1:" + std::to_string(g_port) + "/t/" + std::to_string(i) + "." + entry.second;
}

static std::string newToken() {
  std::random_device random;
  std::string token;
  char hex[9];
  for (int i = 0; i < 4; ++i) {
    std::snprintf(hex, sizeof hex, "%08x", unsigned(random()));
    token += hex;
  }
  return token;
}

static bool oneLineEach(const std::vector<std::string>& headers) {
  for (auto& h : headers)
    if (h.find_first_of("\r\n") != std::string::npos) return false;
  return true;
}

std::string proxyUrl(const std::string& url, const std::vector<std::string>& headers) {
  if (!oneLineEach(headers) || StreamUrls::proxied("/", url) == url || !started()) return {};
  std::lock_guard lock(g_mutex);
  std::string token;
  for (auto& [t, h] : g_headers)
    if (h == headers) token = t;
  if (token.empty()) g_headers[token = newToken()] = headers;
  return StreamUrls::proxied("http://127.0.0.1:" + std::to_string(g_port) + "/p/" + token + "/", url.substr(0, url.find('#')));
}

std::string relayUrl(const std::string& url, const std::vector<std::string>& headers) {
  if (!oneLineEach(headers) || !started()) return {};
  std::lock_guard lock(g_mutex);
  std::string token;
  for (auto& [t, r] : g_relays)
    if (r.url == url && r.headers == headers) token = t;
  if (token.empty()) g_relays[token = newToken()] = {url, headers};
  return "http://127.0.0.1:" + std::to_string(g_port) + "/l/" + token;
}

} // namespace rnwebos::HttpsBridge
