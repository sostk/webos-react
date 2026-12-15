// Host component for <WebView> (C++: ReactWebOS/src/components/webview), used by @react-native-webos/webview:
// its page is drawn by the web engine that package ships (webos/modules/liblightwebview.so).
import * as NativeComponentRegistry from '../../NativeComponent/NativeComponentRegistry';
import {createViewConfig} from '../../NativeComponent/ViewConfig';
import codegenNativeCommands from '../../Utilities/codegenNativeCommands';

export const Commands = codegenNativeCommands({
  supportedCommands: ['goBack', 'goForward', 'reload', 'stopLoading', 'injectJavaScript', 'postMessage', 'loadUrl',
    'requestFocus', 'clearHistory', 'clearCache', 'shouldStartLoadWithRequestCallback'],
});

const event = name => ({registrationName: name});

export default NativeComponentRegistry.get('WebOSWebView', () =>
  createViewConfig({
    uiViewClassName: 'WebOSWebView',
    bubblingEventTypes: {},
    directEventTypes: {
      topLoadingStart: event('onLoadingStart'),
      topLoadingFinish: event('onLoadingFinish'),
      topLoadingError: event('onLoadingError'),
      topLoadingProgress: event('onLoadingProgress'),
      topMessage: event('onMessage'),
      topNavigationStateChange: event('onNavigationStateChange'),
      topShouldStartLoadWithRequest: event('onShouldStartLoadWithRequest'),
    },
    validAttributes: {
      sourceUri: true, sourceHeaders: true, sourceHtml: true, baseUrl: true, sourceKey: true,
      injectedJavaScript: true, injectedJavaScriptBeforeContentLoaded: true, userAgent: true,
      domStorageEnabled: true, cookiesEnabled: true, incognito: true, scrollEnabled: true,
      interceptNavigation: true, blockedUrls: true,
    },
  }),
);
