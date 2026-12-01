#include "DevKeyFifo.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdlib>
#include <cstdio>

namespace rnwebos {

void DevKeyFifo::open(const std::string& path) {
#ifdef RNW_DEV_TOOLS
  unlink(path.c_str());
  if (mkfifo(path.c_str(), 0600) != 0) return;
  fd_ = ::open(path.c_str(), O_RDWR | O_NONBLOCK); // RDWR: never sees EOF when writers leave
  if (fd_ >= 0) std::printf("[dev] key fifo %s\n", path.c_str());
#else
  (void)path;
#endif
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
