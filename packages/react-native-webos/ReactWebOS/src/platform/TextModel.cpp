#include "TextModel.h"
#include <dlfcn.h>
#include <wayland-util.h>
#include <cstdio>
#include <cstring>

namespace rnwebos {
namespace {

// libwayland-client, as LG's SDL loaded it
struct Wl {
  void* (*create_queue)(void*);
  void* (*marshal_constructor)(void*, uint32_t, const wl_interface*, ...);
  void (*marshal)(void*, uint32_t, ...);
  int (*add_listener)(void*, void (**)(void), void*);
  void (*set_queue)(void*, void*);
  int (*roundtrip_queue)(void*, void*);
  int (*dispatch_queue_pending)(void*, void*);
  int (*flush)(void*);
  void (*destroy)(void*);
  const wl_interface* registry;
  const wl_interface* seat;
  const wl_interface* surface;
  bool load() {
    // LG's SDL may have loaded libwayland-client privately (RTLD_LOCAL): then open it by name,
    // which gives the same, already loaded copy (and so the same wl_display)
    void* lib = dlsym(RTLD_DEFAULT, "wl_proxy_marshal_constructor") ? RTLD_DEFAULT
                                                                     : dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_NOLOAD);
    if (!lib) lib = RTLD_DEFAULT;
    auto sym = [lib](const char* n) {
      void* p = dlsym(lib, n);
      if (!p) std::printf("[keyboard] libwayland-client has no %s\n", n);
      return p;
    };
    create_queue = reinterpret_cast<decltype(create_queue)>(sym("wl_display_create_queue"));
    marshal_constructor = reinterpret_cast<decltype(marshal_constructor)>(sym("wl_proxy_marshal_constructor"));
    marshal = reinterpret_cast<decltype(marshal)>(sym("wl_proxy_marshal"));
    add_listener = reinterpret_cast<decltype(add_listener)>(sym("wl_proxy_add_listener"));
    set_queue = reinterpret_cast<decltype(set_queue)>(sym("wl_proxy_set_queue"));
    roundtrip_queue = reinterpret_cast<decltype(roundtrip_queue)>(sym("wl_display_roundtrip_queue"));
    dispatch_queue_pending = reinterpret_cast<decltype(dispatch_queue_pending)>(sym("wl_display_dispatch_queue_pending"));
    flush = reinterpret_cast<decltype(flush)>(sym("wl_display_flush"));
    destroy = reinterpret_cast<decltype(destroy)>(sym("wl_proxy_destroy"));
    registry = static_cast<const wl_interface*>(sym("wl_registry_interface"));
    seat = static_cast<const wl_interface*>(sym("wl_seat_interface"));
    surface = static_cast<const wl_interface*>(sym("wl_surface_interface"));
    return create_queue && marshal_constructor && marshal && add_listener && set_queue && roundtrip_queue &&
        dispatch_queue_pending && flush && destroy && registry && seat && surface;
  }
} wl;

// The protocol's interfaces (wayland-scanner's output for text.xml, written out: the object
// arguments' interfaces are libwayland's, found at run time).
const wl_interface* none[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
const wl_interface* activateTypes[3] = {nullptr, nullptr, nullptr}; // u, wl_seat, wl_surface
const wl_interface* deactivateTypes[1] = {nullptr};                 // wl_seat
const wl_interface* enterTypes[1] = {nullptr};                      // wl_surface
const wl_message modelRequests[] = {
    {"set_surrounding_text", "suu", none},
    {"activate", "uoo", activateTypes},
    {"deactivate", "o", deactivateTypes},
    {"reset", "u", none},
    {"set_cursor_rectangle", "iiii", none},
    {"set_content_type", "uu", none},
    {"invoke_action", "uu", none},
    {"commit", "", none},
    {"show_input_panel", "", none},
    {"hide_input_panel", "", none},
    {"set_max_text_length", "u", none},
    {"set_platform_data", "s", none},
    {"set_enter_key_type", "u", none},
    {"set_input_panel_rect", "iiuu", none},
    {"reset_input_panel_rect", "", none},
};
const wl_message modelEvents[] = {
    {"commit_string", "us", none},
    {"preedit_string", "uss", none},
    {"delete_surrounding_text", "uiu", none},
    {"cursor_position", "uii", none},
    {"preedit_styling", "uuuu", none},
    {"preedit_cursor", "ui", none},
    {"modifiers_map", "a", none},
    {"keysym", "uuuuu", none},
    {"enter", "o", enterTypes},
    {"leave", "", none},
    {"input_panel_state", "u", none},
    {"input_panel_rect", "iiuu", none},
};
const wl_interface textModelInterface = {"text_model", 1, 15, modelRequests, 12, modelEvents};
const wl_interface* createTypes[1] = {&textModelInterface};
const wl_message factoryRequests[] = {{"create_text_model", "n", createTypes}};
const wl_interface textModelFactoryInterface = {"text_model_factory", 1, 1, factoryRequests, 0, nullptr};

// The interfaces in use: the TV's own (libwayland-webos-client), whose request order differs from
// the NDK's text.xml (webOS 6.5: set_enter_key_type is request 6, so show_input_panel is 11, not
// 8; numbered by the NDK's file, hide became set_max_text_length and the compositor dropped the
// client), or else the table above. Requests and events are found by name in whichever it is.
const wl_interface* modelIface = &textModelInterface;
const wl_interface* factoryIface = &textModelFactoryInterface;
int opActivate = -1, opDeactivate = -1, opShowPanel = -1, opHidePanel = -1;

int requestOf(const wl_interface* i, const char* name) {
  for (int k = 0; k < i->method_count; ++k)
    if (std::strcmp(i->methods[k].name, name) == 0) return k;
  return -1;
}

} // namespace

struct TextModelListeners {
  static void global(void* data, void* registry, uint32_t name, const char* interface, uint32_t version) {
    auto* t = static_cast<TextModel*>(data);
    auto bind = [&](const wl_interface* iface) {
      // wl_registry.bind (opcode 0, "usun"): name, then the new id as interface name + version
      return wl.marshal_constructor(registry, 0, iface, name, iface->name, 1u, nullptr);
    };
    if (std::strcmp(interface, "text_model_factory") == 0 && !t->factory_) t->factory_ = bind(factoryIface);
    else if (std::strcmp(interface, "wl_seat") == 0 && !t->seat_) t->seat_ = bind(wl.seat);
    (void)version;
  }
  static void globalRemove(void*, void*, uint32_t) {}
  static void ignored() {}

  static TextModel* of(void* data) { return static_cast<TextModel*>(data); }
  static void commitString(void* d, void*, uint32_t serial, const char* text) {
    of(d)->serial_ = serial;
    std::printf("[keyboard] commit \"%s\"\n", text ? text : "");
    if (text && *text && of(d)->onCommit) of(d)->onCommit(text);
  }
  static void preeditString(void*, void*, uint32_t, const char* text, const char* commit) {
    std::printf("[keyboard] preedit \"%s\" (commit \"%s\")\n", text ? text : "", commit ? commit : "");
  }
  static void deleteSurrounding(void* d, void*, uint32_t, int32_t index, uint32_t length) {
    std::printf("[keyboard] delete %d,%u\n", index, length);
    if (of(d)->onDeleteSurrounding) of(d)->onDeleteSurrounding(index, length);
  }
  static void cursorPosition(void*, void*, uint32_t, int32_t, int32_t) {}
  static void preeditStyling(void*, void*, uint32_t, uint32_t, uint32_t, uint32_t) {}
  static void preeditCursor(void*, void*, uint32_t, int32_t) {}
  static void modifiersMap(void*, void*, wl_array*) {}
  static void keysym(void* d, void*, uint32_t serial, uint32_t, uint32_t sym, uint32_t state, uint32_t) {
    of(d)->serial_ = serial;
    std::printf("[keyboard] keysym 0x%x %s\n", sym, state ? "down" : "up");
    if (of(d)->onKeysym) of(d)->onKeysym(sym, state != 0);
  }
  static void enter(void*, void*, void*) { std::printf("[keyboard] text model entered\n"); }
  static void leave(void*, void*) { std::printf("[keyboard] text model left\n"); }
  static void panelState(void* d, void*, uint32_t state) {
    std::printf("[keyboard] panel state %u\n", state);
    bool up = state != 0;
    if (up == of(d)->panelUp_) return;
    of(d)->panelUp_ = up;
    if (of(d)->onPanel) of(d)->onPanel(up);
  }
  static void panelRect(void*, void*, int32_t x, int32_t y, uint32_t w, uint32_t h) {
    std::printf("[keyboard] panel rect %d,%d %ux%u\n", x, y, w, h);
  }
};

namespace {
void (*registryListener[])(void) = {
    reinterpret_cast<void (*)(void)>(&TextModelListeners::global),
    reinterpret_cast<void (*)(void)>(&TextModelListeners::globalRemove),
};
struct Handler { const char* event; void (*fn)(void); };
const Handler handlers[] = {
    {"commit_string", reinterpret_cast<void (*)(void)>(&TextModelListeners::commitString)},
    {"preedit_string", reinterpret_cast<void (*)(void)>(&TextModelListeners::preeditString)},
    {"delete_surrounding_text", reinterpret_cast<void (*)(void)>(&TextModelListeners::deleteSurrounding)},
    {"keysym", reinterpret_cast<void (*)(void)>(&TextModelListeners::keysym)},
    {"enter", reinterpret_cast<void (*)(void)>(&TextModelListeners::enter)},
    {"leave", reinterpret_cast<void (*)(void)>(&TextModelListeners::leave)},
    {"input_panel_state", reinterpret_cast<void (*)(void)>(&TextModelListeners::panelState)},
    {"input_panel_rect", reinterpret_cast<void (*)(void)>(&TextModelListeners::panelRect)},
};
void (*modelListener[32])(void);
} // namespace

bool TextModel::init(void* display, void* surface) {
  if (!display || !surface) { // LG's SDL 2.0.0 (webOS 1) gives no window info
    std::printf("[keyboard] no Wayland display/surface from SDL: SDL's keyboard\n");
    return false;
  }
  if (!wl.load()) {
    std::printf("[keyboard] libwayland-client lacks what the text_model client needs: SDL's keyboard\n");
    return false;
  }
  if (void* lib = dlopen("libwayland-webos-client.so.1", RTLD_NOW | RTLD_GLOBAL)) {
    auto* m = static_cast<const wl_interface*>(dlsym(lib, "text_model_interface"));
    auto* f = static_cast<const wl_interface*>(dlsym(lib, "text_model_factory_interface"));
    if (m && f) modelIface = m, factoryIface = f;
  }
  opActivate = requestOf(modelIface, "activate");
  opDeactivate = requestOf(modelIface, "deactivate");
  opShowPanel = requestOf(modelIface, "show_input_panel");
  opHidePanel = requestOf(modelIface, "hide_input_panel");
  if (opActivate < 0 || opDeactivate < 0 || opShowPanel < 0 || opHidePanel < 0 || modelIface->event_count > 32) {
    std::printf("[keyboard] this TV's text_model lacks a request we need: SDL's keyboard\n");
    return false;
  }
  for (int k = 0; k < modelIface->event_count; ++k) {
    modelListener[k] = reinterpret_cast<void (*)(void)>(&TextModelListeners::ignored);
    for (const auto& h : handlers)
      if (std::strcmp(modelIface->events[k].name, h.event) == 0) modelListener[k] = h.fn;
  }
  std::printf("[keyboard] text_model from %s: show=%d hide=%d\n",
              modelIface == &textModelInterface ? "our table" : "libwayland-webos-client", opShowPanel, opHidePanel);
  activateTypes[1] = wl.seat;
  activateTypes[2] = wl.surface;
  deactivateTypes[0] = wl.seat;
  enterTypes[0] = wl.surface;
  display_ = display;
  surface_ = surface;
  queue_ = wl.create_queue(display);
  // wl_display.get_registry (opcode 1), on this client's queue (SDL's dispatch never runs it)
  void* wrapper = display;
  registry_ = wl.marshal_constructor(wrapper, 1, wl.registry, nullptr);
  if (!queue_ || !registry_) return false;
  wl.set_queue(registry_, queue_);
  wl.add_listener(registry_, registryListener, this);
  wl.roundtrip_queue(display_, queue_); // the globals (and the binds' replies)
  if (!factory_ || !seat_) {
    std::printf("[keyboard] the compositor has no %s: SDL's keyboard\n", factory_ ? "wl_seat" : "text_model_factory");
    factory_ = nullptr;
    return false;
  }
  wl.set_queue(factory_, queue_);
  wl.set_queue(seat_, queue_);
  std::printf("[keyboard] text_model client ready\n");
  return true;
}

// A text model for each edit: the compositor drops one once its panel closes (webOS 6.5: a later
// activate on it was "invalid object" and ended the app's Wayland connection).
void TextModel::show() {
  if (!factory_) return;
  if (!active_) {
    if (model_) wl.destroy(model_);
    // text_model_factory.create_text_model (opcode 0)
    model_ = wl.marshal_constructor(factory_, 0, modelIface, nullptr);
    if (!model_) return;
    wl.set_queue(model_, queue_);
    wl.add_listener(model_, modelListener, this);
    panelUp_ = false;
    wl.marshal(model_, opActivate, serial_, seat_, surface_);
    active_ = true;
  }
  wl.marshal(model_, opShowPanel);
  wl.flush(display_);
}

void TextModel::hide() {
  if (!model_ || !active_) return;
  if (panelUp_) wl.marshal(model_, opHidePanel);
  wl.marshal(model_, opDeactivate, seat_);
  active_ = false;
  wl.flush(display_);
}

void TextModel::dispatch() {
  if (queue_) wl.dispatch_queue_pending(display_, queue_);
}

} // namespace rnwebos
