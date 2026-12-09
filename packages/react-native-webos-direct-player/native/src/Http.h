// SPDX-License-Identifier: MIT
//
// A file on a web server, read through the TV's libcurl: a thread downloads ahead into memory.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace direct {

using Headers = std::vector<std::pair<std::string, std::string>>;

// Small files, whole. get() is for one thread.
class Fetcher {
 public:
  ~Fetcher();
  Headers headers;
  std::string url; // the last one's, after redirections
  double seconds = 0; // the last one took, from its first byte
  // size -1: all of it
  bool get(const std::string& url, int64_t from, int64_t size, std::vector<uint8_t>& out, std::string& error);
  void wait(int64_t milliseconds);
  void cancel(); // any thread: ends what waits, for good
  bool cancelled() const;

 private:
  void* handle_ = nullptr; // kept, and its connection
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  bool cancelled_ = false;
};

class HttpFile {
 public:
  HttpFile(std::string url, Headers headers) : url_(std::move(url)), headers_(std::move(headers)) {}
  ~HttpFile();
  bool open(std::string& error);
  int read(uint8_t* out, int size); // bytes, 0 at the end, -1 on failure or cancel
  int64_t seek(int64_t to);         // -1: it can't
  int64_t size() const { return size_; }
  void cancel(); // any thread: ends what waits, for good
  std::string error() const { return error_; }

 private:
  void begin(int64_t at);
  void end();
  void download(int64_t at);
  std::string url_;
  Headers headers_;
  std::thread thread_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<uint8_t> ring_;
  size_t head_ = 0, held_ = 0;
  int64_t position_ = 0, size_ = -1;
  bool stop_ = false, cancelled_ = false, done_ = true, answered_ = false, failed_ = false, ranges_ = false;
  std::string error_;
};

} // namespace direct
