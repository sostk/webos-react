#include "HttpStream.h"
#include "../CurlApi.h"
#include "../CurlCookies.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace rnwebos::HttpStream {
namespace {

// what has arrived and not been taken; all under g_mutex
struct State {
  std::string data;
  bool told = false; // a Data event is out for it
  bool ended = false, cancelled = false;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::deque<std::function<void(CURL*)>> g_jobs;
std::map<int, std::shared_ptr<State>> g_states;
int g_idle = 0, g_threads = 0;
constexpr int kThreads = 32;

std::string trimmed(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

struct Job {
  Request req;
  std::function<void(const Event&)> on;
  std::shared_ptr<State> state;
  CURL* curl = nullptr;
  Event response;
  bool responded = false, refused = false;

  bool cancelled() {
    std::lock_guard lock(g_mutex);
    return state->cancelled;
  }

  void respond() {
    if (responded) return;
    responded = true;
    const CurlApi& api = CurlApi::get();
    long code = 0, hops = 0;
    char* url = nullptr;
    api.easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    api.easy_getinfo(curl, CURLINFO_REDIRECT_COUNT, &hops);
    api.easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &url);
    response.type = Event::Response;
    response.id = req.id;
    response.status = int(code);
    response.url = url && *url ? url : req.url;
    response.redirected = hops > 0;
    if (!cancelled()) on(response);
  }

  static size_t onHeader(char* data, size_t size, size_t n, void* self) {
    auto* j = static_cast<Job*>(self);
    std::string line(data, size * n);
    if (line.rfind("HTTP/", 0) == 0) { // a redirect's or a "100 Continue" answer goes when the next comes
      j->response.headers.clear();
      size_t code = line.find(' '), text = code == std::string::npos ? code : line.find(' ', code + 1);
      j->response.statusText = text == std::string::npos ? "" : trimmed(line.substr(text));
    } else if (size_t colon = line.find(':'); colon != std::string::npos) {
      j->response.headers.emplace_back(trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 1)));
    } else if (trimmed(line).empty()) { // the headers' end: the response is there, its body may take a while
      long code = 0;
      CurlApi::get().easy_getinfo(j->curl, CURLINFO_RESPONSE_CODE, &code);
      const bool hop = code >= 300 && code < 400 && code != 304 && code != 300 &&
                       std::any_of(j->response.headers.begin(), j->response.headers.end(),
                                   [](auto& h) { return strcasecmp(h.first.c_str(), "location") == 0; });
      if (hop && j->req.redirect == "error") {
        j->refused = true;
        return 0;
      }
      if (code >= 200 && !(hop && j->req.redirect != "manual")) j->respond();
    }
    return size * n;
  }

  static size_t onData(char* data, size_t size, size_t n, void* self) {
    auto* j = static_cast<Job*>(self);
    j->respond();
    bool tell;
    {
      std::lock_guard lock(g_mutex);
      if (j->state->cancelled) return 0;
      j->state->data.append(data, size * n);
      tell = !j->state->told;
      j->state->told = true;
    }
    if (tell) {
      Event e;
      e.type = Event::Data;
      e.id = j->req.id;
      j->on(e);
    }
    return size * n;
  }

  // (PROGRESSFUNCTION: every TV's libcurl has it) called while nothing arrives, too
  static int onTick(void* self, double, double, double, double) { return static_cast<Job*>(self)->cancelled() ? 1 : 0; }

  std::string perform() {
    const CurlApi& api = CurlApi::get();
    if (!api.ok || !curl) return "networking unavailable (no libcurl)";
    for (auto& h : req.headers)
      if (h.find_first_of("\r\n") != std::string::npos) return "a header has a line break";
    if (cancelled()) return "cancelled";
    curl_slist* list = nullptr;
    for (auto h : req.headers) {
      size_t colon = h.find(':');
      if (colon != std::string::npos && trimmed(h.substr(colon + 1)).empty()) h = h.substr(0, colon) + ";"; // sent empty
      list = api.slist_append(list, h.c_str());
    }
    list = api.slist_append(list, "Expect:");
    api.easy_setopt(curl, CURLOPT_URL, req.url.c_str());
    api.easy_setopt(curl, CURLOPT_FOLLOWLOCATION, req.redirect == "manual" || req.redirect == "error" ? 0L : 1L);
    api.easy_setopt(curl, CURLOPT_MAXREDIRS, 20L);
    api.easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    api.easy_setopt(curl, CURLOPT_USERAGENT, kUserAgent);
    api.easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    api.easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    api.easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
    if (req.method == "HEAD") {
      api.easy_setopt(curl, CURLOPT_NOBODY, 1L);
    } else if (req.method == "POST" || !req.body.empty()) {
      // POST as itself, not by name, so that a 303 (or 301, 302) goes on as a GET
      api.easy_setopt(curl, CURLOPT_POST, 1L);
      api.easy_setopt(curl, CURLOPT_POSTFIELDS, req.body.data());
      api.easy_setopt(curl, CURLOPT_POSTFIELDSIZE, long(req.body.size()));
      bool typed = std::any_of(req.headers.begin(), req.headers.end(),
                               [](auto& h) { return strncasecmp(h.c_str(), "content-type:", 13) == 0; });
      if (!typed) list = api.slist_append(list, "Content-Type:"); // not curl's form type
      if (req.method != "POST") api.easy_setopt(curl, CURLOPT_CUSTOMREQUEST, req.method.c_str());
    } else if (req.method != "GET") {
      api.easy_setopt(curl, CURLOPT_CUSTOMREQUEST, req.method.c_str());
      if (req.method == "PUT" || req.method == "PATCH") list = api.slist_append(list, "Content-Length: 0");
    }
    api.easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    api.easy_setopt(curl, CURLOPT_HEADERFUNCTION, &onHeader);
    api.easy_setopt(curl, CURLOPT_HEADERDATA, this);
    api.easy_setopt(curl, CURLOPT_WRITEFUNCTION, &onData);
    api.easy_setopt(curl, CURLOPT_WRITEDATA, this);
    api.easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    api.easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, &onTick);
    api.easy_setopt(curl, CURLOPT_PROGRESSDATA, this);
    cookies::attach(curl, req.credentials != "omit");
    CURLcode rc = api.easy_perform(curl);
    cookies::changed();
    if (rc == CURLE_OK) respond();
    api.easy_setopt(curl, CURLOPT_HTTPHEADER, nullptr);
    api.slist_free_all(list);
    if (refused) return "unexpected redirect";
    return rc == CURLE_OK ? "" : api.easy_strerror(rc);
  }

  void run(CURL* handle) {
    curl = handle;
    Event e;
    e.type = Event::End;
    e.id = req.id;
    e.error = perform();
    {
      std::lock_guard lock(g_mutex);
      state->ended = true;
      if (state->cancelled || state->data.empty()) g_states.erase(req.id);
      if (state->cancelled) return;
    }
    on(e);
  }
};

void work() {
  const CurlApi& api = CurlApi::get();
  CURL* curl = api.ok ? api.easy_init() : nullptr;
  for (;;) {
    std::function<void(CURL*)> job;
    {
      std::unique_lock lock(g_mutex);
      ++g_idle;
      g_wake.wait(lock, [] { return !g_jobs.empty(); });
      --g_idle;
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
    }
    job(curl);
    if (!curl) continue;
    if (api.easy_reset) api.easy_reset(curl); // keeps its connections
    else {
      api.easy_cleanup(curl);
      curl = api.easy_init();
    }
  }
}

} // namespace

void start(Request request, std::function<void(const Event&)> on) {
  CurlApi::get(); // loaded before any thread uses it
  auto job = std::make_shared<Job>();
  job->req = std::move(request);
  job->on = std::move(on);
  job->state = std::make_shared<State>();
  std::lock_guard lock(g_mutex);
  g_states[job->req.id] = job->state;
  g_jobs.push_back([job](CURL* curl) { job->run(curl); });
  if (g_threads < kThreads && g_idle < int(g_jobs.size())) {
    ++g_threads;
    std::thread(work).detach();
  }
  g_wake.notify_one();
}

void cancel(int id) {
  std::lock_guard lock(g_mutex);
  auto it = g_states.find(id);
  if (it == g_states.end()) return;
  it->second->cancelled = true;
  it->second->data.clear();
  if (it->second->ended) g_states.erase(it);
}

size_t available(int id) {
  std::lock_guard lock(g_mutex);
  auto it = g_states.find(id);
  return it == g_states.end() ? 0 : it->second->data.size();
}

size_t take(int id, uint8_t* out, size_t size) {
  std::lock_guard lock(g_mutex);
  auto it = g_states.find(id);
  if (it == g_states.end()) return 0;
  State& s = *it->second;
  size = std::min(size, s.data.size());
  if (size == s.data.size()) {
    if (size) std::memcpy(out, s.data.data(), size);
    s.data.clear();
    s.data.shrink_to_fit();
  } else {
    std::memcpy(out, s.data.data(), size);
    s.data.erase(0, size);
  }
  if (s.data.empty()) {
    s.told = false;
    if (s.ended) g_states.erase(it);
  }
  return size;
}

} // namespace rnwebos::HttpStream
