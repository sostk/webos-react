// Downloads straight into files and uploads straight from them (expo-file-system), with the TV's
// libcurl: nothing is held in memory. Four at a time, on threads of their own (fetch() has its own).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace rnwebos::FileTransfer {

struct Request {
  int id = 0;
  bool upload = false;
  std::string url, method, path;
  std::vector<std::string> headers; // "Name: value"
  // download: what the file already has is kept, and the rest asked for. `validator` (an ETag or a
  // Last-Modified date) makes the server start over when its file has changed.
  bool resume = false;
  std::string validator;
  // upload: as a multipart form's file field, after these fields; else the file is the body
  bool multipart = false;
  std::string fieldName, mimeType;
  std::vector<std::pair<std::string, std::string>> fields;
};

struct Event {
  int id = 0;
  bool done = false;
  int64_t bytes = 0, total = -1; // of the whole file; total -1: unknown
  // done:
  std::string error; // "" when the server answered
  bool cancelled = false;
  int status = 0;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body; // upload: the answer
};

// `on` is called on a transfer's thread, last with a `done` event, which always comes
void start(Request request, std::function<void(const Event&)> on);
void cancel(int id); // a download's file stays as it is

} // namespace rnwebos::FileTransfer
