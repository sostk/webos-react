// The app's cookies, as Android's and iOS's networking keep them: one jar (a libcurl share
// handle) for fetch/XHR, expo/fetch, file transfers and the media HTTPS bridge. Cookies with an
// expiry are kept in <RNW_DATA_DIR>/cookies.txt (Netscape format) across launches; session
// cookies last until the app exits.
#pragma once
#include <curl/curl.h>

namespace rnwebos::cookies {

// Has request handle e send and keep cookies (or, with use false, neither). Call before each
// request: a reset handle forgets it.
void attach(CURL* e, bool use = true);
// After a request: the jar is saved a few seconds later (once, for a burst of requests).
void changed();
// Writes the jar now, if it changed since it was last written (the app going to the background).
void save();
// Removes every cookie (React Native's Networking.clearCookies). False if there is no jar.
bool clear();

} // namespace rnwebos::cookies
