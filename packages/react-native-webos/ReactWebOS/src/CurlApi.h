// The TV's libcurl, dlopen'd (its SONAME differs between webOS releases), shared by fetch() and
// the media HTTPS bridge. get() loads it once and installs OpenSSL 1.0.x thread locks.
#pragma once
#include <curl/curl.h>

namespace rnwebos {

// Every request's User-Agent, unless the app sets its own: some servers refuse one without.
// (react-native-device-info's getUserAgent says the same, with the TV's version and model)
inline constexpr const char* kUserAgent = "Mozilla/5.0 (Web0S; Linux/SmartTV) react-native-webos";

struct CurlApi {
  decltype(&curl_global_init) global_init{};
  decltype(&curl_easy_init) easy_init{};
  decltype(&curl_easy_setopt) easy_setopt{};
  decltype(&curl_easy_perform) easy_perform{};
  decltype(&curl_easy_getinfo) easy_getinfo{};
  decltype(&curl_easy_cleanup) easy_cleanup{};
  decltype(&curl_easy_reset) easy_reset{}; // optional: a handle reused for the next request
  decltype(&curl_easy_strerror) easy_strerror{};
  decltype(&curl_slist_append) slist_append{};
  decltype(&curl_slist_free_all) slist_free_all{};
  decltype(&curl_share_init) share_init{}; // optional: the cookie jar (CurlCookies.h)
  decltype(&curl_share_setopt) share_setopt{};
  bool ok = false;

  static const CurlApi& get();
};

} // namespace rnwebos
