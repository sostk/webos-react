// SPDX-License-Identifier: MIT
#include "Nal.h"

#include <dlfcn.h>

#include <cstdio>
#include <string>

namespace direct {
namespace {

using Convert = size_t (*)(const uint8_t*, size_t, uint8_t*, size_t);

// libdirectdovi.so, beside this library: only opened for a profile 7 film
Convert dovi() {
  static const Convert f = []() -> Convert {
    Dl_info here{};
    dladdr(reinterpret_cast<void*>(&NalStream::canConvert), &here);
    std::string path = here.dli_fname ? here.dli_fname : "";
    path = path.substr(0, path.rfind('/') + 1) + "libdirectdovi.so";
    void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) std::printf("[direct] no Dolby Vision conversion: %s\n", dlerror());
    return h ? reinterpret_cast<Convert>(dlsym(h, "direct_dovi_to81")) : nullptr;
  }();
  return f;
}

void append(std::vector<uint8_t>& out, const uint8_t* nal, size_t size) {
  out.insert(out.end(), {0, 0, 0, 1});
  out.insert(out.end(), nal, nal + size);
}

} // namespace

bool NalStream::canConvert() { return dovi() != nullptr; }

NalStream::NalStream(bool hevc, const uint8_t* c, size_t size) : hevc_(hevc) {
  if (size < 7 || c[0] != 1) return;
  size_t at;
  auto take = [&](int count) { // units with two-byte lengths
    for (; count > 0 && at + 2 <= size; --count) {
      const size_t n = size_t(c[at] << 8 | c[at + 1]);
      at += 2;
      if (n > size - at) return;
      append(sets_, c + at, n);
      at += n;
    }
  };
  if (hevc) {
    if (size < 23) return;
    lengthSize_ = (c[21] & 3) + 1;
    at = 23;
    for (int arrays = c[22]; arrays > 0 && at + 3 <= size; --arrays) {
      const int count = c[at + 1] << 8 | c[at + 2];
      at += 3;
      take(count);
    }
  } else {
    lengthSize_ = (c[4] & 3) + 1;
    at = 6;
    take(c[5] & 31); // sequence parameter sets
    if (at < size) {
      const int pictures = c[at++];
      take(pictures);
    }
  }
}

void NalStream::unit(std::vector<uint8_t>& out, const uint8_t* nal, size_t size) {
  if (size < 2) return;
  if (convert_) {
    // Profile 7's enhancement layer (type 63, or a layer above 0) can't be fed and is left out; its
    // metadata (type 62) is rewritten, or left out, never passed on as profile 7.
    const int type = nal[0] >> 1 & 63, layer = (nal[0] & 1) << 5 | nal[1] >> 3;
    if (type == 63 || layer != 0) return;
    if (type == 62) {
      uint8_t made[4096];
      if (size_t n = dovi() ? dovi()(nal, size, made, sizeof made) : 0) append(out, made, n);
      return;
    }
  }
  append(out, nal, size);
}

std::vector<uint8_t> NalStream::packet(const uint8_t* d, size_t size, bool key) {
  std::vector<uint8_t> out;
  if (lengthSize_ == 0 && !convert_) {
    out.assign(d, d + size);
    return out;
  }
  out.reserve(size + sets_.size() + 64);
  if (key) out = sets_;
  if (lengthSize_ > 0) {
    for (size_t at = 0; at + size_t(lengthSize_) <= size;) {
      size_t n = 0;
      for (int i = 0; i < lengthSize_; ++i) n = n << 8 | d[at++];
      if (n > size - at) break;
      unit(out, d + at, n);
      at += n;
    }
    return out;
  }
  auto code = [&](size_t from) { // the next start code
    for (; from + 3 <= size; ++from)
      if (d[from] == 0 && d[from + 1] == 0 && d[from + 2] == 1) return from;
    return size;
  };
  for (size_t at = code(0); at < size;) {
    const size_t begin = at + 3;
    at = code(begin);
    size_t end = at;
    while (at < size && end > begin && d[end - 1] == 0) --end; // the next code's first zero
    unit(out, d + begin, end - begin);
  }
  return out;
}

} // namespace direct
