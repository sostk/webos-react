// The URLs inside HLS and DASH manifests, for HttpsBridge's header proxy: a proxied manifest has to
// lead the player to proxied playlists, segments and keys. No dependencies (ReactWebOS/tests).
#pragma once
#include <string>

namespace rnwebos::StreamUrls {

// `ref` as found in a document at `base` (both http or https); other schemes are returned as they are
std::string resolve(const std::string& base, const std::string& ref);

// prefix + "https/host/path" for https://host/path; other schemes are returned as they are
std::string proxied(const std::string& prefix, const std::string& url);
// the other way round, from "https/host/path"; "" if it isn't one
std::string unproxied(const std::string& path);

bool isHls(const std::string& text);
bool isDash(const std::string& text);

// the manifest fetched from `base`, its URLs proxied
std::string rewriteHls(const std::string& text, const std::string& base, const std::string& prefix);
std::string rewriteDash(const std::string& text, const std::string& base, const std::string& prefix);

} // namespace rnwebos::StreamUrls
