// Placeholder HTTP client: every request fails cleanly. Replaced by a libcurl client in M6.
#include <react/http/IHttpClient.h>

namespace facebook::react {
namespace {
struct NoopToken : http::IRequestToken { void cancel() noexcept override {} };
struct UnavailableHttpClient : IHttpClient {
  std::unique_ptr<http::IRequestToken> sendRequest(http::NetworkCallbacks&& cb, const std::string&,
      const std::string& url, const http::Headers&, const http::Body&, uint32_t,
      std::optional<std::string>) override {
    if (cb.onResponseComplete) cb.onResponseComplete("HTTP not implemented yet: " + url, false);
    return std::make_unique<NoopToken>();
  }
};
} // namespace
HttpClientFactory getHttpClientFactory() {
  return [] { return std::make_unique<UnavailableHttpClient>(); };
}
} // namespace facebook::react
