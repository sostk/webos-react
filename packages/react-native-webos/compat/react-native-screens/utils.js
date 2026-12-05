// react-native-screens' utils for webOS: the header search bar is available (drawn by
// SearchBarNativeComponent.js as a text field in the header). Otherwise the library's utils.ts.
// Swapped in by react-native-webos/metro (file-level compat).
import {BackHandler, Platform} from 'react-native';

export const isSearchBarAvailableForCurrentPlatform = ['ios', 'android', 'webos'].includes(Platform.OS);

export const isHeaderBarButtonsAvailableForCurrentPlatform = Platform.OS === 'ios';

export function executeNativeBackPress() {
  BackHandler.exitApp();
  return true;
}

export function parseBooleanToOptionalBooleanNativeProp(prop) {
  switch (prop) {
    case undefined: return 'undefined';
    case true: return 'true';
    case false: return 'false';
  }
}
