// ThorVG's C API from libthorvg.so, packaged into lib/modules/ only for apps that use a library
// drawn with it (lottie-react-native, react-native-svg), and opened when the first view needs it.
#pragma once
#include <string>
#include <thorvg_capi.h>

namespace rnwebos {

struct ThorVG {
#define TVG_FN(name) decltype(&::name) name = nullptr;
  TVG_FN(tvg_engine_init)
  TVG_FN(tvg_swcanvas_create)
  TVG_FN(tvg_swcanvas_set_target)
  TVG_FN(tvg_canvas_add)
  TVG_FN(tvg_canvas_update)
  TVG_FN(tvg_canvas_draw)
  TVG_FN(tvg_canvas_sync)
  TVG_FN(tvg_canvas_destroy)
  TVG_FN(tvg_lottie_animation_new)
  TVG_FN(tvg_animation_get_picture)
  TVG_FN(tvg_animation_set_frame)
  TVG_FN(tvg_animation_get_total_frame)
  TVG_FN(tvg_animation_get_duration)
  TVG_FN(tvg_animation_del)
  TVG_FN(tvg_picture_new)
  TVG_FN(tvg_picture_load_data)
  TVG_FN(tvg_picture_get_size)
  TVG_FN(tvg_picture_set_size)
  TVG_FN(tvg_paint_translate)
  TVG_FN(tvg_paint_unref)
  TVG_FN(tvg_font_load_data)
  // SVG elements' shapes (presses): optional, null in an older libthorvg.so
  TVG_FN(tvg_accessor_generate_id)
  TVG_FN(tvg_picture_get_paint)
  TVG_FN(tvg_paint_get_aabb)
  TVG_FN(tvg_paint_intersects)
#undef TVG_FN
};

// The loaded API, or nullptr (then `error` says why: not in this app, or another version).
const ThorVG* thorvg(const std::string& appDir, std::string& error);

} // namespace rnwebos
