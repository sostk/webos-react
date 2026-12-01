#include <react/renderer/textlayoutmanager/TextLayoutManager.h>
#include "TextLayout.h"
#include <cmath>

namespace facebook::react {

TextLayoutManager::TextLayoutManager(const std::shared_ptr<const ContextContainer>& contextContainer)
    : contextContainer_(contextContainer), textMeasureCache_(kSimpleThreadSafeCacheSizeCap) {}

TextMeasurement TextLayoutManager::measure(const AttributedStringBox& box,
                                           const ParagraphAttributes& paragraphAttributes,
                                           const TextLayoutContext& layoutContext,
                                           const LayoutConstraints& constraints) const {
  const auto& text = box.getValue();
  const float scale = layoutContext.pointScaleFactor > 0 ? layoutContext.pointScaleFactor : 1.0f;
  auto compute = [&]() {
      auto r = rnwebos::layoutParagraph(text, paragraphAttributes, constraints.maximumSize.width, scale);
    TextMeasurement m;
    // round up to the pixel grid, like the other platforms, so text never wraps at paint time
    m.size = constraints.clamp({std::ceil(r.width * scale) / scale, std::ceil(r.height * scale) / scale});
    for (const auto& f : text.getFragments())
      if (f.isAttachment())
        m.attachments.push_back({.frame = {.origin = {0, 0}, .size = {0, 0}}, .isClipped = true});
    return m;
  };
  return textMeasureCache_.get(
      {.attributedString = text, .paragraphAttributes = paragraphAttributes,
       .layoutConstraints = constraints, .pointScaleFactor = scale},
      compute);
}

} // namespace facebook::react
