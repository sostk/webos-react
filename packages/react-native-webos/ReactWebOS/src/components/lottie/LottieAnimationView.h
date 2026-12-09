// lottie-react-native's native view (LottieAnimationView) on webOS: the props and events of its
// codegen spec. The renderer (render/LottieRenderer) plays the animation with ThorVG.
#pragma once
#include <string>
#include <react/renderer/components/view/ConcreteViewShadowNode.h>
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ConcreteComponentDescriptor.h>

namespace facebook::react {

extern const char LottieAnimationViewComponentName[];

// colorFilters: [{keypath, color}] (render/LottieColorFilters.h)
struct LottieColorFilterProp {
  std::string keypath;
  SharedColor color;
  bool operator==(const LottieColorFilterProp& o) const { return keypath == o.keypath && color == o.color; }
};

class LottieAnimationViewProps final : public ViewProps {
 public:
  LottieAnimationViewProps() = default;
  LottieAnimationViewProps(const PropsParserContext& context, const LottieAnimationViewProps& source, const RawProps& raw);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name, const RawValue& value);
  std::string sourceJson;         // the animation itself (require('x.json'), an object)
  std::string sourceURL;          // http(s)://, file:// or a path in the app
  std::string sourceName;         // a file name in the app's bundle (iOS/Android assets)
  std::string sourceDotLottieURI; // .lottie (zip): render/DotLottie.h
  std::string imageAssetsFolder;  // where image assets are (in the app, else a path): images/<name>
  std::string resizeMode{"contain"}; // contain | cover | center
  Float progress{0};
  Float speed{1};
  bool loop{true};
  bool autoPlay{false};
  std::vector<LottieColorFilterProp> colorFilters;
};

class LottieAnimationViewEventEmitter : public ViewEventEmitter {
 public:
  using ViewEventEmitter::ViewEventEmitter;
  void onAnimationLoaded() const { dispatchEvent("animationLoaded", folly::dynamic::object()); }
  void onAnimationFinish(bool isCancelled) const {
    dispatchEvent("animationFinish", folly::dynamic::object("isCancelled", isCancelled));
  }
  void onAnimationFailure(const std::string& error) const {
    dispatchEvent("animationFailure", folly::dynamic::object("error", error));
  }
};

using LottieAnimationViewShadowNode =
    ConcreteViewShadowNode<LottieAnimationViewComponentName, LottieAnimationViewProps, LottieAnimationViewEventEmitter>;
using LottieAnimationViewComponentDescriptor = ConcreteComponentDescriptor<LottieAnimationViewShadowNode>;

} // namespace facebook::react
