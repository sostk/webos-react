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
  // One injected input, in arrival order.
  static constexpr uint32_t kShiftFlag = 1u << 24, kCtrlFlag = 1u << 25; // on an Event's key code
  // "press X" (down only), "release X" (up only), "repeat X" (a held key's repeat): a key held
  // across something, e.g. a system dialog; a bare "X" is a down and an up
  static constexpr uint32_t kPressOnly = 1u << 26, kReleaseOnly = 1u << 27, kRepeatFlag = 1u << 28;
  struct Event { char kind; uint32_t code; std::string text; float x, y, wheel; }; // kind: k=key t=text m/d/u/w=pointer
  std::vector<Event> pollEvents();
  std::vector<uint32_t> poll(); // webOS key codes received since the last call
  // "pointer X Y", "click", "wheel N" lines (window pixels), collected by poll()
  struct Pointer { char kind; float x, y, wheel; };
  std::vector<Pointer> takePointer() { auto p = std::move(pointer_); pointer_.clear(); return p; }
  // "text <utf8>" lines: what the TV keyboard would commit
  std::vector<std::string> takeText() { auto t = std::move(text_); text_.clear(); return t; }
  ~DevKeyFifo();

 private:
  int fd_{-1};
  std::string buf_;
  std::vector<Pointer> pointer_;
  std::vector<std::string> text_;
  float px_{960}, py_{540};
};

} // namespace rnwebos
