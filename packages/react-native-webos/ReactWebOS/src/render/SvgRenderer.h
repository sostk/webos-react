// Draws react-native-svg's documents (WebOSSvgView) with ThorVG: rendered in software at the
// view's size in pixels into a texture, again only when the document or that size changes.
#pragma once
#include <GLES2/gl2.h>
#include <cstdint>
#include <string>
#include <unordered_map>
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
  const Frame* frame(facebook::react::Tag tag, const std::string& doc, int width, int height);
  // After a mount: forget the views no longer mounted.
  void retain(const std::unordered_set<facebook::react::Tag>& mounted);

 private:
  struct View {
    std::string doc;
    int w = 0, h = 0;
    bool failed = false;
    Frame out;
  };
  std::string appDir_;
  std::unordered_map<facebook::react::Tag, View> views_;
  uint64_t versions_ = 0;
};

} // namespace rnwebos
