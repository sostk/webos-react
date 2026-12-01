// Native modal dialog for Alert.alert on webOS: drawn above every surface, owns the remote while
// open (Left/Right choose, OK confirms, BACK cancels when cancelable).
#pragma once
#include "GLPainter.h"
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace rnwebos {

struct DialogSpec {
  std::string title, message;
  std::vector<std::string> buttons;   // in display order
  int cancelIndex = -1;               // button chosen by BACK, -1 = none
  std::vector<int> destructive;       // indices drawn in red
  bool cancelable = true;             // BACK dismisses even without a cancel button
};

// result: button index, or -1 when dismissed without one
using DialogResult = std::function<void(int)>;

class DialogOverlay {
 public:
  void request(DialogSpec spec, DialogResult result); // any thread
  bool adoptPending();                                // UI thread: returns true if one opened
  bool isOpen() const { return open_; }
  bool onKey(uint32_t webosCode);                     // UI thread; true = consumed, repaint
  void paint(GLPainter& painter, int fbWidth, int fbHeight, float scale);

 private:
  void finish(int index);
  std::mutex mutex_;
  std::vector<std::pair<DialogSpec, DialogResult>> pending_;
  std::vector<std::pair<DialogSpec, DialogResult>> queue_; // shown one after another
  bool open_ = false;
  int focused_ = 0;
};

} // namespace rnwebos
