// HTTP for fetch()/XMLHttpRequest/Image, using the TV's own libcurl (and so its TLS stack and CA
// store). libcurl's SONAME differs between webOS releases (.so.4 / .so.5), so it is dlopen'd by
// candidate list rather than linked: a DT_NEEDED on the wrong name would stop the app at exec().
#include <react/http/IHttpClient.h>

#include <curl/curl.h>
#include <dlfcn.h>
#include <folly/io/IOBuf.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace facebook::react {
namespace {

struct CurlApi {
  decltype(&curl_global_init) global_init{};
  decltype(&curl_easy_init) easy_init{};
  decltype(&curl_easy_setopt) easy_setopt{};
  decltype(&curl_easy_perform) easy_perform{};
  decltype(&curl_easy_getinfo) easy_getinfo{};
  decltype(&curl_easy_cleanup) easy_cleanup{};
  decltype(&curl_easy_strerror) easy_strerror{};
  decltype(&curl_slist_append) slist_append{};
  decltype(&curl_slist_free_all) slist_free_all{};
  bool ok = false;

  static const CurlApi& get() {
    static CurlApi api = [] {
      CurlApi a;
      void* h = nullptr;
      for (const char* n : {"libcurl.so.4", "libcurl.so.5", "libcurl-gnutls.so.4", "libcurl.so"})
        if ((h = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
      if (!h) {
        std::fprintf(stderr, "[http] libcurl not found: networking disabled\n");
        return a;
      }
#define RNW_SYM(field, name) a.field = reinterpret_cast<decltype(a.field)>(dlsym(h, name))
      RNW_SYM(global_init, "curl_global_init");
      RNW_SYM(easy_init, "curl_easy_init");
      RNW_SYM(easy_setopt, "curl_easy_setopt");
      RNW_SYM(easy_perform, "curl_easy_perform");
      RNW_SYM(easy_getinfo, "curl_easy_getinfo");
      RNW_SYM(easy_cleanup, "curl_easy_cleanup");
      RNW_SYM(easy_strerror, "curl_easy_strerror");
      RNW_SYM(slist_append, "curl_slist_append");
      RNW_SYM(slist_free_all, "curl_slist_free_all");
#undef RNW_SYM
      a.ok = a.global_init && a.easy_init && a.easy_setopt && a.easy_perform && a.easy_getinfo &&
             a.easy_cleanup && a.easy_strerror && a.slist_append && a.slist_free_all;
      if (a.ok) a.global_init(CURL_GLOBAL_ALL);
      return a;
    }();
    return api;
  }
};

struct Token : http::IRequestToken {
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  void cancel() noexcept override { cancelled->store(true); }
};

struct Transfer {
  http::NetworkCallbacks cb;
  std::shared_ptr<std::atomic<bool>> cancelled;
  http::Headers responseHeaders;
  bool headersDelivered = false;
  CURL* easy = nullptr;
  std::string body;
  int64_t received = 0;
  int64_t total = -1;
  int64_t reported = 0;

  void deliverHeaders() {
    if (headersDelivered) return;
    headersDelivered = true;
    long code = 0;
    CurlApi::get().easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &code);
    double len = -1;
    CurlApi::get().easy_getinfo(easy, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &len);
    total = len >= 0 ? int64_t(len) : -1;
    if (cb.onResponse) cb.onResponse(uint16_t(code), responseHeaders);
  }

  static size_t onHeader(char* data, size_t size, size_t n, void* self) {
    auto* t = static_cast<Transfer*>(self);
    std::string line(data, size * n);
    if (line.rfind("HTTP/", 0) == 0) t->responseHeaders.clear(); // redirects: keep the last response
    auto colon = line.find(':');
    if (colon != std::string::npos) {
      auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
      };
      t->responseHeaders.emplace_back(trim(line.substr(0, colon)), trim(line.substr(colon + 1)));
    }
    return size * n;
  }

  static size_t onData(char* data, size_t size, size_t n, void* self) {
    auto* t = static_cast<Transfer*>(self);
    if (t->cancelled->load()) return 0; // aborts the transfer
    t->deliverHeaders();
    size_t len = size * n;
    t->received += int64_t(len);
    if (t->cb.sendIncrementalUpdates && t->cb.onBodyIncremental) {
      t->cb.onBodyIncremental(t->received, t->total, folly::IOBuf::copyBuffer(data, len));
    } else {
      t->body.append(data, len);
      if (t->cb.sendProgressUpdates && t->cb.onBodyProgress && t->received - t->reported > 64 * 1024) {
        t->reported = t->received;
        t->cb.onBodyProgress(t->received, t->total);
      }
    }
    return len;
  }
};

class CurlHttpClient : public IHttpClient {
 public:
  std::unique_ptr<http::IRequestToken> sendRequest(http::NetworkCallbacks&& callbacks, const std::string& method,
                                                   const std::string& url, const http::Headers& headers,
                                                   const http::Body& body, uint32_t timeout,
                                                   std::optional<std::string>) override {
    auto token = std::make_unique<Token>();
    auto cancelled = token->cancelled;
    std::string payload = body.string ? *body.string : std::string();
    std::thread([cb = std::move(callbacks), method, url, headers, payload, timeout, cancelled]() mutable {
      const CurlApi& api = CurlApi::get();
      if (!api.ok) {
        if (cb.onResponseComplete) cb.onResponseComplete("networking unavailable (no libcurl)", false);
        return;
      }
      Transfer t;
      t.cb = std::move(cb);
      t.cancelled = cancelled;
      t.easy = api.easy_init();
      CURL* e = t.easy;
      curl_slist* hdrs = nullptr;
      for (const auto& [k, v] : headers) hdrs = api.slist_append(hdrs, (k + ": " + v).c_str());
      api.easy_setopt(e, CURLOPT_URL, url.c_str());
      api.easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
      api.easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
      api.easy_setopt(e, CURLOPT_ACCEPT_ENCODING, ""); // whatever the TV's curl supports
      api.easy_setopt(e, CURLOPT_CONNECTTIMEOUT, 30L);
      if (timeout > 0) api.easy_setopt(e, CURLOPT_TIMEOUT_MS, long(timeout));
      if (hdrs) api.easy_setopt(e, CURLOPT_HTTPHEADER, hdrs);
      if (method == "GET") {
        api.easy_setopt(e, CURLOPT_HTTPGET, 1L);
      } else if (method == "HEAD") {
        api.easy_setopt(e, CURLOPT_NOBODY, 1L);
      } else {
        api.easy_setopt(e, CURLOPT_CUSTOMREQUEST, method.c_str());
        if (!payload.empty() || method == "POST" || method == "PUT" || method == "PATCH") {
          api.easy_setopt(e, CURLOPT_POSTFIELDS, payload.data());
          api.easy_setopt(e, CURLOPT_POSTFIELDSIZE, long(payload.size()));
        }
      }
      api.easy_setopt(e, CURLOPT_HEADERFUNCTION, &Transfer::onHeader);
      api.easy_setopt(e, CURLOPT_HEADERDATA, &t);
      api.easy_setopt(e, CURLOPT_WRITEFUNCTION, &Transfer::onData);
      api.easy_setopt(e, CURLOPT_WRITEDATA, &t);
      CURLcode rc = api.easy_perform(e);
      if (rc == CURLE_OK) t.deliverHeaders();
      if (!t.cancelled->load()) {
        if (rc == CURLE_OK && !t.body.empty() && t.cb.onBody) t.cb.onBody(folly::IOBuf::copyBuffer(t.body));
        if (t.cb.onResponseComplete)
          t.cb.onResponseComplete(rc == CURLE_OK ? std::string() : std::string(api.easy_strerror(rc)),
                                  rc == CURLE_OPERATION_TIMEDOUT);
      }
      if (hdrs) api.slist_free_all(hdrs);
      api.easy_cleanup(e);
    }).detach();
    return token;
  }
};

} // namespace

HttpClientFactory getHttpClientFactory() {
  return [] { return std::make_unique<CurlHttpClient>(); };
}

} // namespace facebook::react
