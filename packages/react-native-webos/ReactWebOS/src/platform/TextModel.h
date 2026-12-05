// The TV's on-screen keyboard through webOS's own Wayland protocol (text_model, from
// wayland-webos/text.xml), not LG's SDL: SDL_StartTextInput crashed about 1 launch in 5 with
// SIGSEGV in wl_proxy_marshal_constructor (LG's SDL used a stale or uninitialised text_model
// proxy). This client binds text_model_factory and a wl_seat on its own event queue, makes its
// own text_model for the app's surface (a new one per edit) and shows or hides the panel with it; the panel's text
// (commit_string), keys (keysym), state and rect come back as events. Wayland is used through
// the library LG's SDL loaded (dlsym), so nothing links to it; init() is false where the TV's
// compositor or library lacks something, and the window then keeps SDL's keyboard.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace rnwebos {

class TextModel {
 public:
  bool init(void* wlDisplay, void* wlSurface);
  bool ready() const { return factory_ != nullptr; }
  void show();
  void hide();
  // after SDL has pumped (it reads the display's socket): this client's events
  void dispatch();
  bool panelUp() const { return panelUp_; }

  std::function<void(const std::string&)> onCommit;            // text typed on the panel
  std::function<void(uint32_t keysym, bool pressed)> onKeysym; // the panel's keys (X keysyms)
  std::function<void(int index, uint32_t length)> onDeleteSurrounding;
  std::function<void(bool up)> onPanel;                        // the panel's state changed

 private:
  void* display_ = nullptr;
  void* surface_ = nullptr;
  void* queue_ = nullptr;
  void* registry_ = nullptr;
  void* factory_ = nullptr;
  void* seat_ = nullptr;
  void* model_ = nullptr;
  bool active_ = false, panelUp_ = false;
  uint32_t serial_ = 0;
  friend struct TextModelListeners;
};

} // namespace rnwebos
