// <WebView> on webOS, native half (@react-native-webos/webview's JS drives it): a page run by the web
// engine library the app ships (lib/modules/liblightwebview.so), drawn in the view by
// render/WebViewRenderer and given the remote while it has focus.
#pragma once
#include <string>
#include <folly/dynamic.h>
#include <react/renderer/components/view/ConcreteViewShadowNode.h>
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ConcreteComponentDescriptor.h>

namespace facebook::react {

extern const char WebOSWebViewComponentName[];

class WebOSWebViewProps final : public ViewProps {
 public:
  WebOSWebViewProps() = default;
  WebOSWebViewProps(const PropsParserContext& context, const WebOSWebViewProps& source, const RawProps& raw);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name, const RawValue& value);
  // the page: a URL with request headers ("Name: value" lines), or markup with the URL it stands for.
  // sourceKey changes when JS wants the same source loaded again.
  std::string sourceUri;
  std::string sourceHeaders;
  std::string sourceHtml;
  std::string baseUrl;
  int sourceKey{0};
  std::string injectedJavaScript;                     // after each page loads
  std::string injectedJavaScriptBeforeContentLoaded;  // before its own scripts
  std::string userAgent;
  bool domStorageEnabled{true};
  bool cookiesEnabled{true};
  bool incognito{false};          // nothing kept between launches
  bool scrollEnabled{true};
  bool interceptNavigation{false};  // onShouldStartLoadWithRequest: JS answers each navigation
  std::string blockedUrls;          // a regular expression: requests whose URL matches are not made
};

class WebOSWebViewEventEmitter : public ViewEventEmitter {
 public:
  using ViewEventEmitter::ViewEventEmitter;
  // loadingStart, loadingFinish, loadingError, loadingProgress, message, shouldStartLoadWithRequest,
  // navigationStateChange, consoleMessage: react-native-webview's nativeEvent objects
  void onWebEvent(const std::string& type, folly::dynamic payload) const {
    dispatchEvent(type, std::move(payload), RawEvent::Category::Discrete);
  }
};

using WebOSWebViewShadowNode = ConcreteViewShadowNode<WebOSWebViewComponentName, WebOSWebViewProps, WebOSWebViewEventEmitter>;
using WebOSWebViewComponentDescriptor = ConcreteComponentDescriptor<WebOSWebViewShadowNode>;

} // namespace facebook::react
