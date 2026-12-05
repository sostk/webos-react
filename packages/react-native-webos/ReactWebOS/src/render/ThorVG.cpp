#include "ThorVG.h"
#include <dlfcn.h>
#include <cstdio>

namespace rnwebos {

const ThorVG* thorvg(const std::string& appDir, std::string& error) {
  static ThorVG api;
  static enum { Unknown, Loaded, Missing } state = Unknown;
  static std::string why;
  if (state == Unknown) {
    state = Missing;
    std::string path = appDir + "/lib/modules/libthorvg.so";
    void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) {
      why = "libthorvg.so is not in this app (" + std::string(dlerror()) + ")";
    } else {
      bool ok = true;
#define TVG_LOAD(name) ok &= (api.name = reinterpret_cast<decltype(api.name)>(dlsym(h, #name))) != nullptr;
      TVG_LOAD(tvg_engine_init)
      TVG_LOAD(tvg_swcanvas_create)
      TVG_LOAD(tvg_swcanvas_set_target)
      TVG_LOAD(tvg_canvas_add)
      TVG_LOAD(tvg_canvas_update)
      TVG_LOAD(tvg_canvas_draw)
      TVG_LOAD(tvg_canvas_sync)
      TVG_LOAD(tvg_canvas_destroy)
      TVG_LOAD(tvg_lottie_animation_new)
      TVG_LOAD(tvg_animation_get_picture)
      TVG_LOAD(tvg_animation_set_frame)
      TVG_LOAD(tvg_animation_get_total_frame)
      TVG_LOAD(tvg_animation_get_duration)
      TVG_LOAD(tvg_animation_del)
      TVG_LOAD(tvg_picture_new)
      TVG_LOAD(tvg_picture_load_data)
      TVG_LOAD(tvg_picture_get_size)
      TVG_LOAD(tvg_picture_set_size)
      TVG_LOAD(tvg_paint_translate)
      TVG_LOAD(tvg_paint_unref)
      TVG_LOAD(tvg_font_load_data)
#undef TVG_LOAD
#define TVG_OPTIONAL(name) api.name = reinterpret_cast<decltype(api.name)>(dlsym(h, #name));
      TVG_OPTIONAL(tvg_accessor_generate_id)
      TVG_OPTIONAL(tvg_picture_get_paint)
      TVG_OPTIONAL(tvg_paint_get_aabb)
      TVG_OPTIONAL(tvg_paint_intersects)
#undef TVG_OPTIONAL
      // two rendering threads besides the UI thread: TVs have 2-4 cores, the JS thread needs one
      if (!ok || api.tvg_engine_init(2) != TVG_RESULT_SUCCESS) why = "libthorvg.so is not the version this runtime needs";
      else state = Loaded;
    }
    std::printf("[thorvg] %s\n", state == Loaded ? "loaded" : why.c_str());
  }
  if (state != Loaded) { error = why; return nullptr; }
  return &api;
}

} // namespace rnwebos
