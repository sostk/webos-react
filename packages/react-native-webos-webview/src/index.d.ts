import * as React from 'react';
import {NativeSyntheticEvent, StyleProp, ViewProps, ViewStyle} from 'react-native';

export interface WebViewNavigation {
  url: string; title: string; loading: boolean; canGoBack: boolean; canGoForward: boolean;
  lockIdentifier: number; navigationType: string; mainDocumentURL?: string;
}
export interface WebViewError extends WebViewNavigation { domain?: string; code: number; description: string }
export interface WebViewMessage extends WebViewNavigation { data: string }
export interface ShouldStartLoadRequest extends WebViewNavigation { isTopFrame: boolean }

export type WebViewSource =
  | {uri: string; headers?: Record<string, string>; method?: 'GET'}
  | {html: string; baseUrl?: string};

export interface WebViewProps extends ViewProps {
  source?: WebViewSource;
  containerStyle?: StyleProp<ViewStyle>;
  originWhitelist?: string[];
  injectedJavaScript?: string;
  injectedJavaScriptBeforeContentLoaded?: string;
  userAgent?: string;
  applicationNameForUserAgent?: string;
  domStorageEnabled?: boolean;
  /** Nothing kept between launches: cookies and localStorage */
  incognito?: boolean;
  scrollEnabled?: boolean;
  /**
   * Requests whose URL matches are not made (ads, trackers): a regular expression, or a list of them.
   * Read when the page is created; changing it later has no effect.
   */
  blockedUrls?: string | RegExp | Array<string | RegExp>;
  startInLoadingState?: boolean;
  renderLoading?: () => React.ReactElement;
  renderError?: (domain: string | undefined, code: number, description: string) => React.ReactElement;
  onLoadStart?: (e: NativeSyntheticEvent<WebViewNavigation>) => void;
  onLoad?: (e: NativeSyntheticEvent<WebViewNavigation>) => void;
  onLoadEnd?: (e: NativeSyntheticEvent<WebViewNavigation | WebViewError>) => void;
  onLoadProgress?: (e: NativeSyntheticEvent<WebViewNavigation & {progress: number}>) => void;
  onError?: (e: NativeSyntheticEvent<WebViewError>) => void;
  onMessage?: (e: NativeSyntheticEvent<WebViewMessage>) => void;
  onNavigationStateChange?: (e: WebViewNavigation) => void;
  onShouldStartLoadWithRequest?: (e: ShouldStartLoadRequest) => boolean;
}

export declare class WebView extends React.Component<WebViewProps> {
  goBack(): void;
  goForward(): void;
  reload(): void;
  stopLoading(): void;
  injectJavaScript(script: string): void;
  postMessage(data: string): void;
  requestFocus(): void;
  clearHistory(): void;
  clearCache(includeDiskFiles?: boolean): void;
  static isFileUploadSupported(): Promise<boolean>;
}
export default WebView;
