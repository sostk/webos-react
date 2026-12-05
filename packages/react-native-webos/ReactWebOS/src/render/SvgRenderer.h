// Draws react-native-svg's documents (WebOSSvgView) with ThorVG: rendered in software at the
// view's size in pixels into a texture, again only when the document or that size changes.
// Pressable elements (a focusable view among the elements: <g id="rnw<tag>">) keep the
// document's ThorVG canvas, for their bounds (focus) and exact shape (the pointer).
#pragma once
#include <GLES2/gl2.h>
#include <cstdint>
#include <string>
#include <optional>
#include <unordered_map>
#include <vector>
#include <react/renderer/graphics/Rect.h>
#include <unordered_set>
#include <react/renderer/core/ReactPrimitives.h>

namespace rnwebos {

class SvgRenderer {
 public:
  ~SvgRenderer();
  void setAppDir(const std::string& dir) { appDir_ = dir; }
  struct Frame {
    GLuint texture = 0;
    uint64_t version = 0;
  };
  // The view's document drawn at width x height pixels; nullptr if it can't be (no ThorVG, bad SVG).
  // `pressable`: the tags of its pressable elements (each a <g id="rnw<tag>"> in `doc`).
  const Frame* frame(facebook::react::Tag tag, const std::string& doc, int width, int height,
                     const std::vector<facebook::react::Tag>& pressable = {});
  // A pressable element's bounds, as fractions of its <svg> view (nullopt: not drawn).
  std::optional<facebook::react::Rect> bounds(facebook::react::Tag svgView, facebook::react::Tag element) const;
  // Whether a point (fractions of the <svg> view) is on the element's shape.
  bool hit(facebook::react::Tag svgView, facebook::react::Tag element, float fx, float fy) const;
  // Pressable elements' bounds changed since the last call (focus must look again).
  bool takeShapesChanged() { bool c = shapesChanged_; shapesChanged_ = false; return c; }
  // After a mount: forget the views no longer mounted.
  void retain(const std::unordered_set<facebook::react::Tag>& mounted);

 private:
  struct View {
    std::string doc;
    int w = 0, h = 0;
    bool failed = false;
    Frame out;
    // kept while the document has pressable elements
    void* canvas = nullptr;
    std::vector<uint32_t> pixels;
    std::unordered_map<facebook::react::Tag, void*> paints; // element -> its Tvg_Paint
    std::unordered_map<facebook::react::Tag, facebook::react::Rect> shapes; // fractions of the view
  };
  void release(View& v);
  std::string appDir_;
  std::unordered_map<facebook::react::Tag, View> views_;
  uint64_t versions_ = 0;
  bool shapesChanged_ = false;
};

} // namespace rnwebos
