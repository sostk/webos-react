// Native modal dialog for Alert.alert / Alert.prompt on webOS: drawn above every surface, owns the
// remote while open (Left/Right choose, OK confirms, BACK cancels when cancelable). A prompt has a
// text field above the buttons: it opens with the field focused and the TV keyboard up; Enter on
// the keyboard confirms with the affirmative button, BACK closes the keyboard, Up/Down move between
// the field (OK edits it again) and the buttons.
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
  bool prompt = false;                // a text field (Alert.prompt)
  bool secure = false;                // shown as bullets
  std::string text;                   // the field's initial text
};

// result: button index, or -1 when dismissed without one; the prompt's text ("" for an alert)
using DialogResult = std::function<void(int, const std::string&)>;

class DialogOverlay {
 public:
  void request(DialogSpec spec, DialogResult result); // any thread
  bool adoptPending();                                // UI thread: returns true if one opened
  bool isOpen() const { return open_; }
  bool onKey(uint32_t webosCode);                     // UI thread; true = consumed, repaint
  bool onText(const std::string& utf8);               // UI thread: typed text, while the field is edited
  // Magic Remote (points): hovering a button focuses it, a click chooses it (on the field: edits
  // it); a click elsewhere is the OK key (the highlighted button). Returns true if the dialog
  // changed (repaint). With the pointer shown, the remote's OK is a click, not a key.
  bool onPointer(float x, float y, bool click);
  bool isEditing() const { return open_ && editing_; }
  void keyboardClosed() { editing_ = false; } // the TV closed the panel: the field stays, unedited
  void setKeyboardHandler(std::function<void(bool)> h) { keyboard_ = std::move(h); }
  void paint(GLPainter& painter, int fbWidth, int fbHeight, float scale);
  // Audio Guidance: what has focus (a key that changes with the dialog shown and with each focus
  // move; -1 when closed), and what to say about it: with `intro`, the dialog's title and message
  // first (when it has just opened)
  long speechKey() const { return open_ ? serial_ * 1000L + (fieldFocused_ ? 999 : focused_) : -1; }
  std::string speech(bool intro) const;

 private:
  void finish(int index);
  int affirmative() const;    // the button Enter confirms with: the last non-cancel one
  void setEditing(bool on);
  std::function<void(bool)> keyboard_;
  bool editing_ = false;      // the TV keyboard is up for the field
  bool fieldFocused_ = false; // focus on the field (else on button focused_)
  std::string text_;
  std::mutex mutex_;
  std::vector<std::pair<DialogSpec, DialogResult>> pending_;
  std::vector<std::pair<DialogSpec, DialogResult>> queue_; // shown one after another
  bool open_ = false;
  long serial_ = 0; // dialogs shown
  int focused_ = 0;
  struct HitRect { float x, y, w, h; bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
  std::vector<HitRect> buttonRects_; // as last painted (points)
  HitRect fieldRect_{0, 0, 0, 0};
};

} // namespace rnwebos
