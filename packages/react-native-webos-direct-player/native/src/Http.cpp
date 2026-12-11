// SPDX-License-Identifier: MIT
#include "Http.h"

#include <curl/curl.h>
#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <strings.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace direct {
namespace {

constexpr size_t kAhead = 12 << 20;
constexpr int kTries = 5;

struct Curl {
  decltype(&curl_global_init) global{};
  decltype(&curl_easy_init) init{};
  decltype(&curl_easy_setopt) set{};
  decltype(&curl_easy_perform) perform{};
  decltype(&curl_easy_getinfo) info{};
  decltype(&curl_easy_cleanup) cleanup{};
  decltype(&curl_easy_strerror) strerror{};
  decltype(&curl_slist_append) append{};
  decltype(&curl_slist_free_all) freeList{};
  bool ok = false;
};

// OpenSSL 1.0 (webOS 1 - 5) is only safe on several threads with locks from the application. The
// runtime installs them with its first request; this is for when the first is ours.
std::vector<pthread_mutex_t>* g_locks;
void lockOpenSsl() {
  std::string path;
  dl_iterate_phdr([](dl_phdr_info* i, size_t, void* out) {
    if (!i->dlpi_name || !std::strstr(i->dlpi_name, "libcrypto.so")) return 0;
    *static_cast<std::string*>(out) = i->dlpi_name;
    return 1;
  }, &path);
  void* h = path.empty() ? nullptr : dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD);
  if (!h) return;
  auto count = reinterpret_cast<int (*)()>(dlsym(h, "CRYPTO_num_locks"));
  auto current = reinterpret_cast<void* (*)()>(dlsym(h, "CRYPTO_get_locking_callback"));
  auto install = reinterpret_cast<void (*)(void (*)(int, int, const char*, int))>(dlsym(h, "CRYPTO_set_locking_callback"));
  if (!count || !install || (current && current())) return;
  g_locks = new std::vector<pthread_mutex_t>(size_t(count()));
  for (auto& m : *g_locks) pthread_mutex_init(&m, nullptr);
  install([](int mode, int n, const char*, int) {
    if (mode & 1) pthread_mutex_lock(&(*g_locks)[size_t(n)]);
    else pthread_mutex_unlock(&(*g_locks)[size_t(n)]);
  });
}

const Curl& curl() {
  static const Curl c = [] {
    Curl x;
    void* h = nullptr;
    for (const char* name : {"libcurl.so.4", "libcurl.so.5"})
      if ((h = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
    if (!h) return x;
    auto find = [&](auto& f, const char* name) { return (f = reinterpret_cast<std::decay_t<decltype(f)>>(dlsym(h, name))) != nullptr; };
    x.ok = find(x.global, "curl_global_init") & find(x.init, "curl_easy_init") & find(x.set, "curl_easy_setopt") & find(x.perform, "curl_easy_perform") &
           find(x.info, "curl_easy_getinfo") & find(x.cleanup, "curl_easy_cleanup") & find(x.strerror, "curl_easy_strerror") &
           find(x.append, "curl_slist_append") & find(x.freeList, "curl_slist_free_all");
    if (x.ok) {
      x.global(CURL_GLOBAL_DEFAULT);
      lockOpenSsl();
    }
    return x;
  }();
  return c;
}

} // namespace

Fetcher::~Fetcher() {
  if (handle_) curl().cleanup(handle_);
}
void Fetcher::cancel() {
  std::lock_guard lock(mutex_);
  cancelled_ = true;
  changed_.notify_all();
}
bool Fetcher::cancelled() const {
  std::lock_guard lock(mutex_);
  return cancelled_;
}
void Fetcher::wait(int64_t milliseconds) {
  std::unique_lock lock(mutex_);
  changed_.wait_for(lock, std::chrono::milliseconds(milliseconds), [&] { return cancelled_; });
}

bool Fetcher::get(const std::string& from, int64_t at, int64_t size, std::vector<uint8_t>& out, std::string& error) {
  const Curl& c = curl();
  if (!c.ok) {
    error = "this TV's libcurl could not be used";
    return false;
  }
  curl_slist* list = nullptr;
  bool agent = false;
  for (auto& [name, value] : headers) {
    agent |= strcasecmp(name.c_str(), "User-Agent") == 0;
    list = c.append(list, (name + ": " + value).c_str());
  }
  bool ok = false;
  for (int tries = 0; !ok && tries < 3 && !cancelled(); ++tries) {
    if (tries) wait(500 << tries);
    if (!handle_) handle_ = c.init();
    CURL* h = handle_;
    out.clear();
    c.set(h, CURLOPT_URL, from.c_str());
    c.set(h, CURLOPT_USERAGENT, agent ? nullptr : "Mozilla/5.0 (Web0S; Linux/SmartTV) react-native-webos");
    c.set(h, CURLOPT_HTTPHEADER, list);
    const std::string range = std::to_string(at) + "-" + (size >= 0 ? std::to_string(at + size - 1) : "");
    const bool part = at > 0 || size >= 0;
    c.set(h, CURLOPT_RANGE, part ? range.c_str() : nullptr);
    c.set(h, CURLOPT_ENCODING, part ? nullptr : ""); // (what the TV can unpack)
    c.set(h, CURLOPT_FOLLOWLOCATION, 1L);
    c.set(h, CURLOPT_MAXREDIRS, 10L);
    c.set(h, CURLOPT_NOSIGNAL, 1L);
    c.set(h, CURLOPT_CONNECTTIMEOUT, 15L);
    c.set(h, CURLOPT_LOW_SPEED_LIMIT, 100L);
    c.set(h, CURLOPT_LOW_SPEED_TIME, 20L);
    c.set(h, CURLOPT_NOPROGRESS, 0L);
    c.set(h, CURLOPT_PROGRESSDATA, this);
    c.set(h, CURLOPT_PROGRESSFUNCTION, static_cast<int (*)(void*, double, double, double, double)>([](void* p, double, double, double, double) -> int { return static_cast<Fetcher*>(p)->cancelled(); }));
    c.set(h, CURLOPT_WRITEDATA, &out);
    c.set(h, CURLOPT_WRITEFUNCTION, static_cast<size_t (*)(char*, size_t, size_t, void*)>([](char* data, size_t a, size_t b, void* p) -> size_t {
      auto& v = *static_cast<std::vector<uint8_t>*>(p);
      if (v.size() + a * b > size_t(150) << 20) return 0;
      v.insert(v.end(), data, data + a * b);
      return a * b;
    }));
    const CURLcode result = c.perform(h);
    long code = 0;
    c.info(h, CURLINFO_RESPONSE_CODE, &code);
    double first = 0, total = 0;
    c.info(h, CURLINFO_STARTTRANSFER_TIME, &first);
    c.info(h, CURLINFO_TOTAL_TIME, &total);
    seconds = total - first;
    const char* last = nullptr;
    c.info(h, CURLINFO_EFFECTIVE_URL, &last);
    url = last ? last : from;
    if (result != CURLE_OK) error = c.strerror(result);
    else if (code >= 400) error = "the server answered " + std::to_string(code);
    else ok = true;
    if (ok && part && code == 200 && size >= 0) { // the server sent all of it
      if (int64_t(out.size()) < at + size) ok = false, error = "the server can't send part of the file";
      else out = std::vector<uint8_t>(out.begin() + at, out.begin() + at + size);
    }
    if (!ok && code >= 400 && code < 500) break;
    if (!ok) {
      c.cleanup(handle_);
      handle_ = nullptr;
    }
  }
  if (list) {
    if (handle_) c.set(handle_, CURLOPT_HTTPHEADER, nullptr);
    c.freeList(list);
  }
  return ok;
}

HttpFile::~HttpFile() {
  cancel();
  end();
}

void HttpFile::cancel() {
  std::lock_guard lock(mutex_);
  cancelled_ = stop_ = true;
  changed_.notify_all();
}

void HttpFile::end() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
    changed_.notify_all();
  }
  if (thread_.joinable()) thread_.join();
}

void HttpFile::begin(int64_t at) {
  end();
  std::lock_guard lock(mutex_);
  if (cancelled_) return;
  ring_.resize(kAhead);
  head_ = held_ = 0;
  position_ = at;
  stop_ = done_ = answered_ = failed_ = false;
  thread_ = std::thread([this, at] { download(at); });
}

void HttpFile::download(int64_t at) {
  const Curl& c = curl();
  struct Transfer {
    HttpFile* file;
    CURL* handle;
    int64_t at;
  } t{this, c.init(), at};
  CURL* h = t.handle;
  curl_slist* list = nullptr;
  bool agent = false;
  for (auto& [name, value] : headers_) {
    agent |= strcasecmp(name.c_str(), "User-Agent") == 0;
    list = c.append(list, (name + ": " + value).c_str());
  }
  c.set(h, CURLOPT_URL, url_.c_str());
  if (!agent) c.set(h, CURLOPT_USERAGENT, "Mozilla/5.0 (Web0S; Linux/SmartTV) react-native-webos");
  if (list) c.set(h, CURLOPT_HTTPHEADER, list);
  const std::string range = std::to_string(at) + "-";
  c.set(h, CURLOPT_RANGE, range.c_str());
  c.set(h, CURLOPT_FOLLOWLOCATION, 1L);
  c.set(h, CURLOPT_MAXREDIRS, 10L);
  c.set(h, CURLOPT_NOSIGNAL, 1L);
  c.set(h, CURLOPT_CONNECTTIMEOUT, 15L);
  c.set(h, CURLOPT_NOPROGRESS, 0L);
  c.set(h, CURLOPT_PROGRESSDATA, this);
  c.set(h, CURLOPT_PROGRESSFUNCTION, static_cast<int (*)(void*, double, double, double, double)>([](void* p, double, double, double, double) -> int {
    auto* f = static_cast<HttpFile*>(p);
    std::lock_guard lock(f->mutex_);
    return f->stop_;
  }));
  c.set(h, CURLOPT_HEADERDATA, &t);
  c.set(h, CURLOPT_HEADERFUNCTION, static_cast<size_t (*)(char*, size_t, size_t, void*)>([](char* line, size_t a, size_t b, void* p) -> size_t {
    auto& t = *static_cast<Transfer*>(p);
    const std::string s(line, a * b);
    if (strncasecmp(s.c_str(), "content-range:", 14) == 0) {
      if (size_t slash = s.find('/'); slash != std::string::npos && isdigit(s[slash + 1])) {
        std::lock_guard lock(t.file->mutex_);
        t.file->size_ = std::strtoll(s.c_str() + slash + 1, nullptr, 10);
        t.file->ranges_ = true;
      }
    } else if (strncasecmp(s.c_str(), "accept-ranges:", 14) == 0 && s.find("bytes", 14) != std::string::npos) {
      // a whole file can come back for "bytes=0-" (Cloudflare does) and still take ranges
      std::lock_guard lock(t.file->mutex_);
      t.file->ranges_ = true;
    }
    return a * b;
  }));
  c.set(h, CURLOPT_WRITEDATA, &t);
  c.set(h, CURLOPT_WRITEFUNCTION, static_cast<size_t (*)(char*, size_t, size_t, void*)>([](char* data, size_t a, size_t b, void* p) -> size_t {
    auto& t = *static_cast<Transfer*>(p);
    HttpFile& f = *t.file;
    size_t n = a * b;
    if (!f.answered_) {
      long code = 0;
      double length = -1;
      curl().info(t.handle, CURLINFO_RESPONSE_CODE, &code);
      curl().info(t.handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &length);
      if (code >= 400 || (t.at > 0 && code != 206)) return 0;
      std::lock_guard lock(f.mutex_);
      if (f.size_ < 0 && length > 0) f.size_ = t.at + int64_t(length);
      f.answered_ = true;
      f.changed_.notify_all();
    }
    std::unique_lock lock(f.mutex_);
    while (n > 0) {
      f.changed_.wait(lock, [&] { return f.stop_ || f.held_ < f.ring_.size(); });
      if (f.stop_) return 0;
      const size_t tail = (f.head_ + f.held_) % f.ring_.size();
      const size_t take = std::min({n, f.ring_.size() - f.held_, f.ring_.size() - tail});
      std::memcpy(f.ring_.data() + tail, data, take);
      f.held_ += take;
      data += take;
      n -= take;
      f.changed_.notify_all();
    }
    return a * b;
  }));
  const CURLcode result = c.perform(h);
  long code = 0;
  c.info(h, CURLINFO_RESPONSE_CODE, &code);
  c.cleanup(h);
  c.freeList(list);
  std::lock_guard lock(mutex_);
  done_ = true;
  if (!stop_) {
    if (code >= 400) error_ = "the server answered " + std::to_string(code);
    else if (at > 0 && code == 200) error_ = "the server can't send part of the file";
    else if (result != CURLE_OK) error_ = c.strerror(result);
    failed_ = result != CURLE_OK || code >= 400;
  }
  changed_.notify_all();
}

bool HttpFile::open(std::string& error) {
  if (!curl().ok) {
    error = "this TV's libcurl could not be used";
    return false;
  }
  begin(0);
  std::unique_lock lock(mutex_);
  changed_.wait(lock, [&] { return cancelled_ || done_ || answered_; });
  if (answered_ && !cancelled_) return true;
  error = error_.empty() ? "nothing was received" : error_;
  return false;
}

int HttpFile::read(uint8_t* out, int size) {
  for (int tries = 0;;) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return cancelled_ || held_ > 0 || done_; });
    if (cancelled_) return -1;
    if (held_ > 0) {
      const size_t n = std::min({size_t(size), held_, ring_.size() - head_});
      std::memcpy(out, ring_.data() + head_, n);
      head_ = (head_ + n) % ring_.size();
      held_ -= n;
      position_ += int64_t(n);
      changed_.notify_all();
      return int(n);
    }
    if (size_ < 0 ? !failed_ : position_ >= size_) return 0;
    if (!ranges_ || ++tries > kTries) return -1; // the connection was lost: carry on from here
    std::printf("[direct] connection lost at %lld (%s): try %d\n", static_cast<long long>(position_), error_.c_str(), tries);
    changed_.wait_for(lock, std::chrono::milliseconds(500 << tries), [&] { return cancelled_; });
    if (cancelled_) return -1;
    const int64_t at = position_;
    lock.unlock();
    begin(at);
  }
}

int64_t HttpFile::seek(int64_t to) {
  {
    std::lock_guard lock(mutex_);
    if (cancelled_ || to < 0) return -1;
    if (to >= position_ && to - position_ <= int64_t(held_)) { // already here
      const size_t skip = size_t(to - position_);
      head_ = (head_ + skip) % ring_.size();
      held_ -= skip;
      position_ = to;
      changed_.notify_all();
      return to;
    }
    if (!ranges_) return -1;
  }
  begin(to);
  return to;
}

} // namespace direct
