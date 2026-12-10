#include "FileTransfer.h"
#include "../CurlApi.h"
#include "../CurlCookies.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

namespace rnwebos::FileTransfer {
namespace {

using Clock = std::chrono::steady_clock;
using Flag = std::shared_ptr<std::atomic<bool>>;

std::mutex g_mutex;
std::condition_variable g_wake;
std::deque<std::function<void()>> g_jobs;
std::map<int, Flag> g_cancel;
int g_idle = 0, g_threads = 0;
constexpr int kThreads = 4;

std::string trimmed(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

struct Job {
  Request req;
  std::function<void(const Event&)> on;
  Flag cancelled;
  CURL* curl = nullptr;
  Event end;
  int fd = -1;
  int64_t offset = 0;      // download: what the file had already
  int64_t moved = 0;       // bytes of the file moved in this transfer
  int64_t total = -1;
  bool answered = false;   // download: the first of the body is here
  bool discard = false;    // download: the body isn't the file
  std::string fileError;
  Clock::time_point reported = Clock::now() - std::chrono::seconds(1);
  // upload: head + file + tail (the form around a multipart one)
  std::string head, tail;
  int64_t fileSize = 0, sent = 0;

  int64_t bodySize() const { return int64_t(head.size()) + fileSize + int64_t(tail.size()); }

  void progress() {
    auto now = Clock::now();
    if (now - reported < std::chrono::milliseconds(200)) return;
    reported = now;
    Event e;
    e.id = req.id;
    e.bytes = offset + moved;
    e.total = total;
    on(e);
  }

  static size_t onHeader(char* data, size_t size, size_t n, void* self) {
    auto* j = static_cast<Job*>(self);
    std::string line(data, size * n);
    if (line.rfind("HTTP/", 0) == 0) j->end.headers.clear(); // redirects: the last answer's
    else if (size_t colon = line.find(':'); colon != std::string::npos)
      j->end.headers.emplace_back(trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 1)));
    return size * n;
  }

  // download: before its body, or at the end of an empty one
  bool answer() {
    if (answered) return true;
    answered = true;
    const CurlApi& api = CurlApi::get();
    long code = 0;
    api.easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    if (offset > 0 && code != 206) {
      if (code != 200) { discard = true; return true; } // an error: the file so far stays
      offset = 0; // all of it again
      if (ftruncate(fd, 0) != 0 || lseek(fd, 0, SEEK_SET) < 0) {
        fileError = std::strerror(errno);
        return false;
      }
    }
    double length = -1;
    api.easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &length);
    if (length >= 0) total = offset + int64_t(length);
    return true;
  }

  static size_t onData(char* data, size_t size, size_t n, void* self) {
    auto* j = static_cast<Job*>(self);
    if (j->cancelled->load()) return 0;
    size_t left = size * n;
    if (j->req.upload) {
      j->end.body.append(data, left);
      return size * n;
    }
    if (!j->answer()) return 0;
    if (j->discard) return size * n;
    while (left > 0) {
      ssize_t w = ::write(j->fd, data, left);
      if (w < 0 && errno == EINTR) continue;
      if (w <= 0) {
        j->fileError = std::strerror(errno);
        return 0;
      }
      data += w;
      left -= size_t(w);
      j->moved += w;
    }
    j->progress();
    return size * n;
  }

  static size_t onRead(char* out, size_t size, size_t n, void* self) {
    auto* j = static_cast<Job*>(self);
    if (j->cancelled->load()) return CURL_READFUNC_ABORT;
    const int64_t headEnd = int64_t(j->head.size()), fileEnd = headEnd + j->fileSize;
    size_t room = size * n, got = 0;
    if (j->sent < headEnd) {
      got = std::min(room, size_t(headEnd - j->sent));
      std::memcpy(out, j->head.data() + j->sent, got);
    } else if (j->sent < fileEnd) {
      ssize_t r;
      do r = ::pread(j->fd, out, std::min(room, size_t(std::min<int64_t>(fileEnd - j->sent, 1 << 20))), off_t(j->sent - headEnd));
      while (r < 0 && errno == EINTR);
      if (r <= 0) {
        j->fileError = r < 0 ? std::strerror(errno) : "it got shorter";
        return CURL_READFUNC_ABORT;
      }
      got = size_t(r);
    } else {
      got = std::min(room, size_t(j->bodySize() - j->sent));
      std::memcpy(out, j->tail.data() + (j->sent - fileEnd), got);
    }
    j->sent += int64_t(got);
    j->moved = std::clamp<int64_t>(j->sent - headEnd, 0, j->fileSize);
    j->progress();
    return got;
  }

  static int onSeek(void* self, curl_off_t at, int origin) { // a redirect: the body again
    auto* j = static_cast<Job*>(self);
    if (origin != SEEK_SET || at < 0 || at > j->bodySize()) return 1;
    j->sent = at;
    return 0;
  }

  // (PROGRESSFUNCTION: every TV's libcurl has it) called while nothing moves, too
  static int onTick(void* self, double, double, double, double) { return static_cast<Job*>(self)->cancelled->load() ? 1 : 0; }

  std::string openFile() {
    fd = ::open(req.path.c_str(), req.upload ? O_RDONLY | O_CLOEXEC : O_WRONLY | O_CREAT | O_CLOEXEC | (req.resume ? 0 : O_TRUNC), 0600);
    if (fd < 0) return std::strerror(errno);
    struct stat st {};
    if (fstat(fd, &st) != 0) return std::strerror(errno);
    if (!S_ISREG(st.st_mode)) return "not a file";
    if (req.upload) total = fileSize = st.st_size;
    else if (req.resume) {
      offset = st.st_size;
      if (lseek(fd, off_t(offset), SEEK_SET) < 0) return std::strerror(errno);
    }
    return "";
  }

  void makeForm() {
    auto quoted = [](const std::string& s) {
      std::string out;
      for (char c : s) out += c == '"' ? "%22" : c == '\r' ? "%0D" : c == '\n' ? "%0A" : std::string(1, c);
      return out;
    };
    std::random_device random;
    char boundary[40];
    std::snprintf(boundary, sizeof boundary, "rnwebos-%08x%08x%08x", unsigned(random()), unsigned(random()), unsigned(random()));
    const std::string mark = std::string("--") + boundary;
    for (auto& [k, v] : req.fields)
      head += mark + "\r\nContent-Disposition: form-data; name=\"" + quoted(k) + "\"\r\n\r\n" + v + "\r\n";
    head += mark + "\r\nContent-Disposition: form-data; name=\"" + quoted(req.fieldName) + "\"; filename=\"" +
            quoted(req.path.substr(req.path.rfind('/') + 1)) + "\"\r\nContent-Type: " + quoted(req.mimeType) + "\r\n\r\n";
    tail = "\r\n" + mark + "--\r\n";
    auto& h = req.headers; // the boundary is ours
    h.erase(std::remove_if(h.begin(), h.end(), [](auto& l) { return strncasecmp(l.c_str(), "content-type:", 13) == 0; }), h.end());
    h.push_back(std::string("Content-Type: multipart/form-data; boundary=") + boundary);
  }

  std::string transfer() {
    if (cancelled->load()) return "cancelled";
    const CurlApi& api = CurlApi::get();
    if (!api.ok) return "networking unavailable (no libcurl)";
    for (auto& h : req.headers)
      if (h.find_first_of("\r\n") != std::string::npos) return "a header has a line break";
    std::string e = openFile();
    if (!e.empty()) return "can't open '" + req.path + "': " + e;
    if (req.upload && req.multipart) makeForm();
    curl = api.easy_init();
    if (!curl) return "networking unavailable";
    curl_slist* list = nullptr;
    for (auto& h : req.headers) list = api.slist_append(list, h.c_str());
    api.easy_setopt(curl, CURLOPT_URL, req.url.c_str());
    api.easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    api.easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    api.easy_setopt(curl, CURLOPT_USERAGENT, kUserAgent);
    api.easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    api.easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L); // give up on a stalled server
    api.easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, req.upload ? 300L : 60L);
    api.easy_setopt(curl, CURLOPT_HEADERFUNCTION, &onHeader);
    api.easy_setopt(curl, CURLOPT_HEADERDATA, this);
    api.easy_setopt(curl, CURLOPT_WRITEFUNCTION, &onData);
    api.easy_setopt(curl, CURLOPT_WRITEDATA, this);
    api.easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    api.easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, &onTick);
    api.easy_setopt(curl, CURLOPT_PROGRESSDATA, this);
    if (req.upload) {
      list = api.slist_append(list, "Expect:");
      api.easy_setopt(curl, CURLOPT_UPLOAD, 1L);
      api.easy_setopt(curl, CURLOPT_CUSTOMREQUEST, req.method.c_str());
      api.easy_setopt(curl, CURLOPT_READFUNCTION, &onRead);
      api.easy_setopt(curl, CURLOPT_READDATA, this);
      api.easy_setopt(curl, CURLOPT_SEEKFUNCTION, &onSeek);
      api.easy_setopt(curl, CURLOPT_SEEKDATA, this);
      api.easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, curl_off_t(bodySize()));
    } else {
      if (!req.method.empty() && req.method != "GET") api.easy_setopt(curl, CURLOPT_CUSTOMREQUEST, req.method.c_str());
      if (offset > 0) {
        list = api.slist_append(list, ("Range: bytes=" + std::to_string(offset) + "-").c_str());
        if (!req.validator.empty()) list = api.slist_append(list, ("If-Range: " + req.validator).c_str());
      }
    }
    if (list) api.easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    cookies::attach(curl);
    CURLcode rc = api.easy_perform(curl);
    cookies::changed();
    long code = 0;
    api.easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    end.status = int(code);
    std::string error;
    if (rc == CURLE_OK && !req.upload) answer();
    if (!fileError.empty()) error = "'" + req.path + "': " + fileError;
    else if (rc != CURLE_OK) error = cancelled->load() ? "cancelled" : api.easy_strerror(rc);
    api.slist_free_all(list);
    api.easy_cleanup(curl);
    curl = nullptr;
    return error;
  }

  void run() {
    end.error = transfer();
    if (fd >= 0 && ::close(fd) != 0 && end.error.empty() && !req.upload) end.error = std::strerror(errno);
    end.cancelled = end.error == "cancelled";
    end.id = req.id;
    end.done = true;
    end.bytes = offset + moved;
    end.total = total;
    {
      std::lock_guard lock(g_mutex);
      g_cancel.erase(req.id);
    }
    on(end);
  }
};

void work() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock lock(g_mutex);
      ++g_idle;
      g_wake.wait(lock, [] { return !g_jobs.empty(); });
      --g_idle;
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
    }
    job();
  }
}

} // namespace

void start(Request request, std::function<void(const Event&)> on) {
  CurlApi::get(); // loaded before any thread uses it
  auto job = std::make_shared<Job>();
  job->req = std::move(request);
  job->on = std::move(on);
  job->cancelled = std::make_shared<std::atomic<bool>>(false);
  std::lock_guard lock(g_mutex);
  g_cancel[job->req.id] = job->cancelled;
  g_jobs.push_back([job] { job->run(); });
  if (g_threads < kThreads && g_idle < int(g_jobs.size())) {
    ++g_threads;
    std::thread(work).detach();
  }
  g_wake.notify_one();
}

void cancel(int id) {
  std::lock_guard lock(g_mutex);
  auto it = g_cancel.find(id);
  if (it != g_cancel.end()) it->second->store(true);
}

} // namespace rnwebos::FileTransfer
