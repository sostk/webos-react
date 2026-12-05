// react-native-screens' core for webOS: webOS counts as a platform with native screens, so its
// Screen takes the native path and its props (stackAnimation, the lifecycle callbacks,
// onHeaderBackButtonClicked, activityState) reach this package's compat views
// (ScreenNativeComponent.js and the others here) instead of a plain view that drops them.
// Otherwise the library's own core.ts. Swapped in by react-native-webos/metro (file-level compat).
import {Platform} from 'react-native';

export const isNativePlatformSupported =
  Platform.OS === 'ios' || Platform.OS === 'android' || Platform.OS === 'windows' || Platform.OS === 'webos';

let ENABLE_SCREENS = isNativePlatformSupported;

export function enableScreens(shouldEnableScreens = true) {
  ENABLE_SCREENS = shouldEnableScreens;
}

let ENABLE_FREEZE = false;

export function enableFreeze(shouldEnableReactFreeze = true) {
  if (!isNativePlatformSupported) return;
  ENABLE_FREEZE = shouldEnableReactFreeze;
}

export function screensEnabled() {
  return ENABLE_SCREENS;
}

export function freezeEnabled() {
  return ENABLE_FREEZE;
}
