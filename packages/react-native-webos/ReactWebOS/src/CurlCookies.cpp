#include "CurlCookies.h"
#include "CurlApi.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace rnwebos::cookies {
namespace {

std::mutex g_locks[CURL_LOCK_DATA_LAST]; // the share handle's, one per kind of data
void lockShare(CURL*, curl_lock_data d, curl_lock_access, void*) { g_locks[d].lock(); }
void unlockShare(CURL*, curl_lock_data d, void*) { g_locks[d].unlock(); }

struct Jar {
  CURLSH* share = nullptr;
  std::string file;    // where cookies with an expiry are kept; empty: nowhere
  std::mutex m;        // for the fields below
  std::string written; // what the file holds
  bool pending = false; // a save is scheduled
};

// a handle on the jar, for reading or changing it
template <typename F>
void withJar(const Jar& j, F&& f) {
  const CurlApi& api = CurlApi::get();
  CURL* h = api.easy_init();
  if (!h) return;
  api.easy_setopt(h, CURLOPT_SHARE, j.share);
  f(api, h);
  api.easy_cleanup(h);
}

// the jar's cookies with an expiry, as the file's lines (session cookies are not kept)
std::string lasting(const Jar& j) {
  std::string out;
  withJar(j, [&](const CurlApi& api, CURL* h) {
    curl_slist* list = nullptr;
    if (api.easy_getinfo(h, CURLINFO_COOKIELIST, &list) != CURLE_OK) return;
    for (curl_slist* l = list; l; l = l->next) {
      // domain, subdomains, path, secure, expiry, name, value: tab separated
      std::string line = l->data;
      size_t at = 0;
      for (int i = 0; i < 4 && at != std::string::npos; ++i) at = line.find('\t', at + (i ? 1 : 0));
      if (at == std::string::npos) continue;
      if (line.compare(at + 1, 2, "0\t") == 0) continue; // a session cookie
      out += line;
      out += '\n';
    }
    if (list) api.slist_free_all(list);
  });
  return out;
}

Jar& jar() {
  static Jar* j = [] {
    auto* j = new Jar;
    const CurlApi& api = CurlApi::get();
    if (!api.ok || !api.share_init || !api.share_setopt || !(j->share = api.share_init())) {
      std::fprintf(stderr, "[http] no cookie jar in this libcurl: cookies are not kept\n");
      return j;
    }
    api.share_setopt(j->share, CURLSHOPT_LOCKFUNC, &lockShare);
    api.share_setopt(j->share, CURLSHOPT_UNLOCKFUNC, &unlockShare);
    api.share_setopt(j->share, CURLSHOPT_SHARE, CURL_LOCK_DATA_COOKIE);
    const char* dir = std::getenv("RNW_DATA_DIR");
    if (dir && *dir) j->file = std::string(dir) + "/cookies.txt";
    std::ifstream in(j->file);
    if (in) {
      withJar(*j, [&](const CurlApi& api, CURL* h) {
        std::string line;
        int n = 0;
        while (std::getline(in, line)) {
          if (line.empty() || (line[0] == '#' && line.rfind("#HttpOnly_", 0) != 0)) continue;
          if (api.easy_setopt(h, CURLOPT_COOKIELIST, line.c_str()) == CURLE_OK) ++n;
        }
        std::printf("[http] %d cookies from %s\n", n, j->file.c_str());
      });
    }
    j->written = lasting(*j);
    return j;
  }();
  return *j;
}

} // namespace

void attach(CURL* e, bool use) {
  Jar& j = jar();
  if (!j.share) return;
  CurlApi::get().easy_setopt(e, CURLOPT_SHARE, use ? j.share : nullptr);
}

void save() {
  Jar& j = jar();
  if (!j.share || j.file.empty()) return;
  std::lock_guard lock(j.m);
  std::string now = lasting(j);
  if (now == j.written) return;
  std::string temp = j.file + ".new";
  {
    std::ofstream out(temp, std::ios::trunc);
    out << "# Netscape HTTP Cookie File\n" << now;
    if (!out.flush()) {
      std::fprintf(stderr, "[http] can't write %s\n", temp.c_str());
      return;
    }
  }
  if (std::rename(temp.c_str(), j.file.c_str()) == 0) j.written = std::move(now);
}

void changed() {
  Jar& j = jar();
  if (!j.share || j.file.empty()) return;
  {
    std::lock_guard lock(j.m);
    if (j.pending) return;
    j.pending = true;
  }
  std::thread([&j] {
    std::this_thread::sleep_for(std::chrono::seconds(3));
    {
      std::lock_guard lock(j.m);
      j.pending = false;
    }
    save();
  }).detach();
}

bool clear() {
  Jar& j = jar();
  if (!j.share) return false;
  withJar(j, [](const CurlApi& api, CURL* h) { api.easy_setopt(h, CURLOPT_COOKIELIST, "ALL"); });
  save();
  return true;
}

} // namespace rnwebos::cookies
