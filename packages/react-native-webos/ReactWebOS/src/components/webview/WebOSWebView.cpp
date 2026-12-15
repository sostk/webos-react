#include "WebOSWebView.h"
#include <react/renderer/core/propsConversions.h>
namespace facebook::react {
const char WebOSWebViewComponentName[] = "WebOSWebView";

WebOSWebViewProps::WebOSWebViewProps(const PropsParserContext& c, const WebOSWebViewProps& s, const RawProps& r)
    : ViewProps(c, s, r),
      sourceUri(convertRawProp(c, r, "sourceUri", s.sourceUri, {})),
      sourceHeaders(convertRawProp(c, r, "sourceHeaders", s.sourceHeaders, {})),
      sourceHtml(convertRawProp(c, r, "sourceHtml", s.sourceHtml, {})),
      baseUrl(convertRawProp(c, r, "baseUrl", s.baseUrl, {})),
      sourceKey(convertRawProp(c, r, "sourceKey", s.sourceKey, 0)),
      injectedJavaScript(convertRawProp(c, r, "injectedJavaScript", s.injectedJavaScript, {})),
      injectedJavaScriptBeforeContentLoaded(
          convertRawProp(c, r, "injectedJavaScriptBeforeContentLoaded", s.injectedJavaScriptBeforeContentLoaded, {})),
      userAgent(convertRawProp(c, r, "userAgent", s.userAgent, {})),
      domStorageEnabled(convertRawProp(c, r, "domStorageEnabled", s.domStorageEnabled, true)),
      cookiesEnabled(convertRawProp(c, r, "cookiesEnabled", s.cookiesEnabled, true)),
      incognito(convertRawProp(c, r, "incognito", s.incognito, false)),
      scrollEnabled(convertRawProp(c, r, "scrollEnabled", s.scrollEnabled, true)),
      interceptNavigation(convertRawProp(c, r, "interceptNavigation", s.interceptNavigation, false)),
      blockedUrls(convertRawProp(c, r, "blockedUrls", s.blockedUrls, {})) {}

void WebOSWebViewProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                                const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  static auto defaults = WebOSWebViewProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceUri);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceHeaders);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceHtml);
    RAW_SET_PROP_SWITCH_CASE_BASIC(baseUrl);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceKey);
    RAW_SET_PROP_SWITCH_CASE_BASIC(injectedJavaScript);
    RAW_SET_PROP_SWITCH_CASE_BASIC(injectedJavaScriptBeforeContentLoaded);
    RAW_SET_PROP_SWITCH_CASE_BASIC(userAgent);
    RAW_SET_PROP_SWITCH_CASE_BASIC(domStorageEnabled);
    RAW_SET_PROP_SWITCH_CASE_BASIC(cookiesEnabled);
    RAW_SET_PROP_SWITCH_CASE_BASIC(incognito);
    RAW_SET_PROP_SWITCH_CASE_BASIC(scrollEnabled);
    RAW_SET_PROP_SWITCH_CASE_BASIC(interceptNavigation);
    RAW_SET_PROP_SWITCH_CASE_BASIC(blockedUrls);
  }
}
} // namespace facebook::react
