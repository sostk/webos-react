// SPDX-License-Identifier: MIT
//
// <WebView> on webOS, with react-native-webview's API: a page drawn into the app by the web engine
// this package ships (Lightwebview), not a browser window over it. Apps that import
// 'react-native-webview' get this one (react-native-webos's Metro config maps it).
//
// The remote: arrows move between the page's links and fields, OK clicks the one focused (a text
// field opens the keyboard), and at the page's edge focus leaves the WebView. The Magic Remote clicks,
// scrolls and hovers in the page.
import React, {forwardRef, useCallback, useEffect, useImperativeHandle, useRef, useState} from 'react';
import {Linking, StyleSheet, View} from 'react-native';
import NativeWebView, {Commands} from 'react-native-webos-core/Libraries/Components/WebView/WebOSWebViewNativeComponent.webos.js';

const DEFAULT_ORIGINS = ['http://*', 'https://*'];

// react-native-webview's originWhitelist: wildcards of the URL's origin
function allowedOrigin(url, origins) {
  if (!origins || /^(about|data|blob|javascript):/i.test(url)) return true;
  const origin = (url.match(/^[a-z][a-z0-9+.-]*:(\/\/[^/?#]*)?/i) ?? [url])[0];
  return origins.some(o => new RegExp('^' + o.replace(/[.+?^${}()|[\]\\]/g, '\\$&').replace(/\*/g, '.*') + '$', 'i')
    .test(origin));
}

function headerLines(headers) {
  return Object.entries(headers ?? {}).map(([k, v]) => `${k}: ${v}\r\n`).join('');
}

let warned = new Set();
function warnOnce(what) {
  if (warned.has(what)) return;
  warned.add(what);
  console.warn(`WebView on webOS: ${what}`);
}

// blockedUrls: one regular expression's source for the engine (a RegExp's source, a string as it is, a list
// as alternatives)
function blockedPattern(v) {
  if (v == null || v === '') return '';
  const one = x => (x instanceof RegExp ? x.source : String(x));
  return Array.isArray(v) ? v.filter(x => x !== '').map(x => `(?:${one(x)})`).join('|') : one(v);
}

const WebView = forwardRef(function WebView(props, ref) {
  const {
    source = {}, style, containerStyle, originWhitelist = DEFAULT_ORIGINS,
    injectedJavaScript, injectedJavaScriptBeforeContentLoaded, userAgent, applicationNameForUserAgent,
    domStorageEnabled = true, incognito = false, scrollEnabled = true, focusable = true,
    javaScriptEnabled = true, blockedUrls,
    startInLoadingState = false, renderLoading, renderError,
    onLoadStart, onLoad, onLoadEnd, onLoadProgress, onError, onMessage, onNavigationStateChange,
    onShouldStartLoadWithRequest, ...rest
  } = props;
  const native = useRef(null);
  const [state, setState] = useState(startInLoadingState ? 'loading' : 'idle'); // idle, loading, error
  const [error, setError] = useState(null);

  if (source.method && source.method !== 'GET') warnOnce('source.method other than GET is not supported (loaded with GET)');
  if (!javaScriptEnabled) warnOnce('javaScriptEnabled={false} is not supported');

  const run = useCallback((name, ...args) => { if (native.current) Commands[name](native.current, ...args); }, []);
  useImperativeHandle(ref, () => ({
    goBack: () => run('goBack'),
    goForward: () => run('goForward'),
    reload: () => run('reload'),
    stopLoading: () => run('stopLoading'),
    injectJavaScript: script => run('injectJavaScript', String(script)),
    // as react-native-webview's: a message event on the page's window (and document)
    postMessage: data => run('postMessage', String(data)),
    requestFocus: () => run('requestFocus'),
    clearHistory: () => run('clearHistory'),
    clearCache: () => run('clearCache'),
    clearFormData: () => {},
  }), [run]);

  const intercept = !!onShouldStartLoadWithRequest || originWhitelist !== DEFAULT_ORIGINS;
  const onShouldStart = useCallback(e => {
    const ev = e.nativeEvent;
    let allow = allowedOrigin(ev.url, originWhitelist);
    if (!allow) Linking.openURL(ev.url).catch(() => {}); // as react-native-webview does
    if (allow && onShouldStartLoadWithRequest) allow = onShouldStartLoadWithRequest(ev) !== false;
    run('shouldStartLoadWithRequestCallback', allow, ev.lockIdentifier);
  }, [originWhitelist, onShouldStartLoadWithRequest, run]);

  useEffect(() => setState(startInLoadingState ? 'loading' : 'idle'), [source.uri, source.html]);

  let ua = userAgent ?? '';
  if (applicationNameForUserAgent) ua = (ua || 'Mozilla/5.0 (Web0S; Linux/SmartTV) Lightwebview') + ' ' + applicationNameForUserAgent;

  const nativeView = (
    <NativeWebView
      {...rest}
      ref={native}
      style={[styles.page, style]}
      focusable={focusable}
      sourceUri={source.html == null ? (source.uri ?? '') : ''}
      sourceHeaders={headerLines(source.headers)}
      sourceHtml={source.html ?? ''}
      baseUrl={source.baseUrl ?? ''}
      injectedJavaScript={injectedJavaScript ?? ''}
      injectedJavaScriptBeforeContentLoaded={injectedJavaScriptBeforeContentLoaded ?? ''}
      userAgent={ua}
      domStorageEnabled={domStorageEnabled}
      cookiesEnabled
      incognito={incognito}
      scrollEnabled={scrollEnabled}
      interceptNavigation={intercept}
      blockedUrls={blockedPattern(blockedUrls)}
      onLoadingStart={e => { onLoadStart?.(e); }}
      onLoadingFinish={e => {
        setState('idle');
        onLoad?.(e);
        onLoadEnd?.(e);
      }}
      onLoadingError={e => {
        setState('error');
        setError(e.nativeEvent);
        onError?.(e);
        onLoadEnd?.(e);
      }}
      onLoadingProgress={onLoadProgress}
      onMessage={onMessage}
      onNavigationStateChange={onNavigationStateChange && (e => onNavigationStateChange(e.nativeEvent))}
      onShouldStartLoadWithRequest={intercept ? onShouldStart : undefined}
    />
  );
  return (
    <View style={[styles.container, containerStyle]}>
      {nativeView}
      {state === 'loading' && renderLoading ? <View style={StyleSheet.absoluteFill}>{renderLoading()}</View> : null}
      {state === 'error' && renderError
        ? <View style={StyleSheet.absoluteFill}>{renderError(error?.domain, error?.code, error?.description)}</View>
        : null}
    </View>
  );
});

const styles = StyleSheet.create({
  container: {flex: 1, overflow: 'hidden'},
  page: {flex: 1, backgroundColor: '#fff'},
});

WebView.isFileUploadSupported = async () => false;

export default WebView;
export {WebView};
