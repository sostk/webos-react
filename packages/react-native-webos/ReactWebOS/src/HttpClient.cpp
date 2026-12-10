// HTTP for fetch()/XMLHttpRequest/Image, using the TV's own libcurl (and so its TLS stack and CA
// store). libcurl's SONAME differs between webOS releases (.so.4 / .so.5), so it is dlopen'd by
// candidate list rather than linked: a DT_NEEDED on the wrong name would stop the app at exec().
#include <react/http/IHttpClient.h>
#include "CurlApi.h"
#include "CurlCookies.h"

#include <curl/curl.h>
#include <dlfcn.h>
#include <folly/io/IOBuf.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <link.h>
#include <pthread.h>
#include <thread>
#include <vector>

namespace facebook::react {
namespace {


// A few worker threads for all transfers: bounded concurrency on TV-class CPUs.
class TransferPool {
 public:
  static TransferPool& shared() {
    static TransferPool* p = new TransferPool(4);
    return *p;
  }
  void post(std::function<void()> job) {
    {
      std::lock_guard lock(mutex_);
      jobs_.push_back(std::move(job));
    }
    cv_.notify_one();
  }

 private:
  explicit TransferPool(int n) {
    for (int i = 0; i < n; ++i)
      std::thread([this] {
        for (;;) {
          std::function<void()> job;
          {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !jobs_.empty(); });
            job = std::move(jobs_.front());
            jobs_.pop_front();
          }
          job();
        }
      }).detach();
  }
  std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> jobs_;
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
    rnwebos::CurlApi::get().easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &code);
    double len = -1;
    rnwebos::CurlApi::get().easy_getinfo(easy, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &len);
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
    auto job = std::make_shared<std::function<void()>>();
    *job = [cb = std::move(callbacks), method, url, headers, payload, timeout, cancelled]() mutable {
      const rnwebos::CurlApi& api = rnwebos::CurlApi::get();
      if (!api.ok) {
        if (cb.onResponseComplete) cb.onResponseComplete("networking unavailable (no libcurl)", false);
        return;
      }
      // One handle per worker thread, reset between requests: it keeps its connections (keep-
      // alive), TLS sessions and DNS cache. A new handle per request made a full TLS handshake,
      // and OpenSSL parsed the CA bundle again, every time: CPU, and many small allocations
      // spread over the workers' malloc arenas.
      thread_local CURL* reused = nullptr;
      CURL* e = nullptr;
      if (reused && api.easy_reset) {
        e = reused;
        reused = nullptr; // taken; given back below
        api.easy_reset(e);
      } else {
        e = api.easy_init();
      }
      Transfer t;
      t.cb = std::move(cb);
      t.cancelled = cancelled;
      t.easy = e;
      curl_slist* hdrs = nullptr;
      for (const auto& [k, v] : headers) hdrs = api.slist_append(hdrs, (k + ": " + v).c_str());
      api.easy_setopt(e, CURLOPT_URL, url.c_str());
      api.easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
      api.easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
      api.easy_setopt(e, CURLOPT_USERAGENT, rnwebos::kUserAgent);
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
      rnwebos::cookies::attach(e);
      CURLcode rc = api.easy_perform(e);
      rnwebos::cookies::changed();
      if (rc == CURLE_OK) t.deliverHeaders();
      if (!t.cancelled->load()) {
        if (rc == CURLE_OK && !t.body.empty() && t.cb.onBody) t.cb.onBody(folly::IOBuf::copyBuffer(t.body));
        if (t.cb.onResponseComplete)
          t.cb.onResponseComplete(rc == CURLE_OK ? std::string() : std::string(api.easy_strerror(rc)),
                                  rc == CURLE_OPERATION_TIMEDOUT);
      }
      if (hdrs) api.slist_free_all(hdrs);
      if (api.easy_reset && !reused) reused = e; // kept for this thread's next request
      else api.easy_cleanup(e);
    };
    rnwebos::CurlApi::get(); // load curl (and install OpenSSL locks) before any worker uses it
    TransferPool::shared().post([job] { (*job)(); });
    return token;
  }

  bool clearCookies() override { return rnwebos::cookies::clear(); }
};

} // namespace

HttpClientFactory getHttpClientFactory() {
  return [] { return std::make_unique<CurlHttpClient>(); };
}

} // namespace facebook::react
