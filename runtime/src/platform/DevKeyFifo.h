// Developer builds only (RNW_DEV_TOOLS): a FIFO that injects remote keys, for automated tests.
// The webOS compositor reads only real input devices, and LG's key injection API reaches web
// apps but not SDL/Wayland ones, so tests write lines like "down", "ok", "back" or a raw webOS
// key code to /tmp/<binary>-keys.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rnwebos {

class DevKeyFifo {
 public:
  void open(const std::string& path);
  std::vector<uint32_t> poll(); // webOS key codes received since the last call
  ~DevKeyFifo();

 private:
  int fd_{-1};
  std::string buf_;
};

} // namespace rnwebos
