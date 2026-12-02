// <Video> on webOS, native half: a view that marks where the TV's video plane shows through.
// The renderer gives each surface an exported video window (SDL_webOSCreateExportedWindow,
// webOS 5+), keeps it positioned over the view and clears the UI to transparent there; JS
// (react-native-webos Video) plays media into that window through com.webos.media.
#pragma once
#include <string>
#include <react/renderer/components/view/ConcreteViewShadowNode.h>
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ConcreteComponentDescriptor.h>

namespace facebook::react {

extern const char WebOSVideoSurfaceComponentName[];

class WebOSVideoSurfaceProps final : public ViewProps {
 public:
  WebOSVideoSurfaceProps() = default;
  WebOSVideoSurfaceProps(const PropsParserContext& context, const WebOSVideoSurfaceProps& source, const RawProps& raw);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name, const RawValue& value);
  // the video's own size (from the media's sourceInfo): the exported window's source rect.
  // 0 = not known yet; the window is placed once it is.
  int sourceWidth{0};
  int sourceHeight{0};
  // the NDL player slot showing in this surface (-1: none yet)
  int mediaSlot{-1};
  std::string resizeMode{"contain"}; // contain | cover | stretch
};

class WebOSVideoSurfaceEventEmitter : public ViewEventEmitter {
 public:
  using ViewEventEmitter::ViewEventEmitter;
  // windowId: exported video window to play into ("" when the TV has none: fullscreen video)
  void onVideoWindow(const std::string& windowId) const {
    dispatchEvent("videoWindow", folly::dynamic::object("windowId", windowId), RawEvent::Category::Discrete);
  }
};

using WebOSVideoSurfaceShadowNode =
    ConcreteViewShadowNode<WebOSVideoSurfaceComponentName, WebOSVideoSurfaceProps, WebOSVideoSurfaceEventEmitter>;
using WebOSVideoSurfaceComponentDescriptor = ConcreteComponentDescriptor<WebOSVideoSurfaceShadowNode>;

} // namespace facebook::react
