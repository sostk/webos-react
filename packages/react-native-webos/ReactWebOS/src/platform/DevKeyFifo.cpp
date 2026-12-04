#include "DevKeyFifo.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdlib>
#include <cstdio>

namespace rnwebos {

void DevKeyFifo::open(const std::string& path) {
#ifdef RNW_DEV_TOOLS
  // The FIFO lives in its own directory: in a sticky world-writable directory such as /tmp,
  // fs.protected_fifos (webOS 7+) stops root opening the app user's FIFO with O_CREAT, which is
  // how a shell's `echo key > fifo` opens it
  auto slash = path.rfind('/');
  if (slash != std::string::npos && slash > 0) {
    std::string dir = path.substr(0, slash);
    mkdir(dir.c_str(), 0777);
    chmod(dir.c_str(), 0777);
  }
  unlink(path.c_str());
  if (mkfifo(path.c_str(), 0600) != 0) return;
  fd_ = ::open(path.c_str(), O_RDWR | O_NONBLOCK); // RDWR: never sees EOF when writers leave
  if (fd_ >= 0) std::printf("[dev] key fifo %s\n", path.c_str());
#else
  (void)path;
#endif
}

std::vector<DevKeyFifo::Event> DevKeyFifo::pollEvents() {
  std::vector<Event> out;
  if (fd_ < 0) return out;
  char tmp[256];
  ssize_t n;
  while ((n = read(fd_, tmp, sizeof tmp)) > 0) buf_.append(tmp, size_t(n));
  size_t nl;
  while ((nl = buf_.find('\n')) != std::string::npos) {
    std::string w = buf_.substr(0, nl);
    buf_.erase(0, nl + 1);
    float a = 0, b = 0;
    if (w.rfind("text ", 0) == 0) out.push_back({'t', 0, w.substr(5), 0, 0, 0});
    else if (std::sscanf(w.c_str(), "pointer %f %f", &a, &b) == 2) { px_ = a; py_ = b; out.push_back({'m', 0, {}, a, b, 0}); }
    else if (w == "click") { out.push_back({'d', 0, {}, px_, py_, 0}); out.push_back({'u', 0, {}, px_, py_, 0}); }
    else if (std::sscanf(w.c_str(), "wheel %f", &a) == 1) out.push_back({'w', 0, {}, px_, py_, a});
    else {
      static const std::pair<const char*, uint32_t> names[] = {{"left", 37}, {"up", 38}, {"right", 39}, {"down", 40},
                                                               {"ok", 13}, {"back", 461}, {"backspace", 8},
                                                               {"home", 36}, {"end", 35}, {"delete", 46}, {"a", 65},
                                                               {"play", 415}, {"pause", 19}, {"stop", 413}, {"rewind", 412},
                                                               {"fastforward", 417}, {"playpause", 179}, {"red", 403},
                                                               {"green", 404}, {"yellow", 405}, {"blue", 406}, {"info", 457},
                                                               {"channelup", 427}, {"channeldown", 428}};
      uint32_t mods = 0; // "shift+left", "ctrl+a": keyboard modifiers (kShiftFlag, kCtrlFlag)
      for (bool more = true; more;) {
        more = false;
        if (w.rfind("shift+", 0) == 0) { mods |= kShiftFlag; w.erase(0, 6); more = true; }
        if (w.rfind("ctrl+", 0) == 0) { mods |= kCtrlFlag; w.erase(0, 5); more = true; }
        if (w.rfind("press ", 0) == 0) { mods |= kPressOnly; w.erase(0, 6); more = true; }
        if (w.rfind("release ", 0) == 0) { mods |= kReleaseOnly; w.erase(0, 8); more = true; }
        if (w.rfind("repeat ", 0) == 0) { mods |= kRepeatFlag | kPressOnly; w.erase(0, 7); more = true; }
      }
      uint32_t code = 0;
      for (auto& [name, c] : names) if (w == name) code = c;
      if (!code && !w.empty()) code = uint32_t(std::strtoul(w.c_str(), nullptr, 10));
      if (code) out.push_back({'k', code | mods, {}, 0, 0, 0});
    }
  }
  return out;
}

std::vector<uint32_t> DevKeyFifo::poll() {
  std::vector<uint32_t> keys;
  if (fd_ < 0) return keys;
  char tmp[256];
  ssize_t n;
  while ((n = read(fd_, tmp, sizeof tmp)) > 0) buf_.append(tmp, size_t(n));
  size_t nl;
  while ((nl = buf_.find('\n')) != std::string::npos) {
    std::string w = buf_.substr(0, nl);
    buf_.erase(0, nl + 1);
    float a = 0, b = 0;
    if (std::sscanf(w.c_str(), "pointer %f %f", &a, &b) == 2) { px_ = a; py_ = b; pointer_.push_back({'m', a, b, 0}); continue; }
    if (w == "click") { pointer_.push_back({'d', px_, py_, 0}); pointer_.push_back({'u', px_, py_, 0}); continue; }
    if (std::sscanf(w.c_str(), "wheel %f", &a) == 1) { pointer_.push_back({'w', px_, py_, a}); continue; }
    if (w.rfind("text ", 0) == 0) { text_.push_back(w.substr(5)); continue; }
    if (w == "backspace") { keys.push_back(8); continue; }
    if (w == "left") keys.push_back(37);
    else if (w == "up") keys.push_back(38);
    else if (w == "right") keys.push_back(39);
    else if (w == "down") keys.push_back(40);
    else if (w == "ok") keys.push_back(13);
    else if (w == "back") keys.push_back(461);
    else if (!w.empty()) keys.push_back(uint32_t(std::strtoul(w.c_str(), nullptr, 10)));
  }
  return keys;
}

DevKeyFifo::~DevKeyFifo() {
  if (fd_ >= 0) close(fd_);
}

} // namespace rnwebos
