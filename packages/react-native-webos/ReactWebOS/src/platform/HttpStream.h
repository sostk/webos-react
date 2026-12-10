// HTTP requests whose response is handed over as it arrives (expo/fetch), with the TV's libcurl.
// A thread per request while it runs, as a stream may stay open for long; idle threads are kept,
// with their connections, for the next ones.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace rnwebos::HttpStream {

struct Request {
  int id = 0;
  std::string url, method, body;
  std::vector<std::string> headers; // "Name: value"
  std::string redirect;             // "follow", "manual" or "error"
  std::string credentials;          // "omit": no cookies sent or kept (expo/fetch)
};

struct Event {
  enum Type { Response, Data, End } type = End;
  int id = 0;
  // Response:
  int status = 0;
  std::string statusText, url;
  bool redirected = false;
  std::vector<std::pair<std::string, std::string>> headers;
  // End:
  std::string error; // "" when all of it came
};

// `on` is called on the request's thread: Response once, Data when there is something to take (again
// only once that has been taken), End last. After a cancel nothing more comes.
void start(Request request, std::function<void(const Event&)> on);
void cancel(int id);
size_t available(int id);
// moves up to `size` bytes into `out`; a request that has ended is forgotten once all is taken
size_t take(int id, uint8_t* out, size_t size);

} // namespace rnwebos::HttpStream
