// Loopback HTTP front for HTTPS media, for players that only fetch http: (webOS 1's NDL media).
// The player gets http://127.0.0.1:<port>/m/<n>; each request (Range passed through, so seeking
// works) is fetched from the registered https URL with the TV's libcurl. Only registered URLs
// are served, and only on the loopback interface.
#pragma once
#include <string>

namespace rnwebos::HttpsBridge {

// http URL the player can load for `httpsUrl`, or "" when the bridge cannot start
std::string localUrl(const std::string& httpsUrl);

// http URL that serves `text`, a playlist of the kind `ext` ("m3u8", "mpd"): a stream with one of
// its audio tracks (Video.js). "" when the bridge cannot start.
std::string textUrl(const std::string& text, const std::string& ext);

} // namespace rnwebos::HttpsBridge
