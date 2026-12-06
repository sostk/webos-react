// expo's getBundleUrl (expo/build/utils/getBundleUrl.native.js) on webOS: the bundle's URL when it
// comes from Metro, else null. React Native's C++ host gives an empty scriptURL for a bundle read
// from a file (iOS and Android give its path), which Expo's own would pass to new URL().
// Swapped in by react-native-webos/metro.
import {TurboModuleRegistry} from 'react-native';

export function getBundleUrl() {
  let scriptURL;
  try {
    scriptURL = TurboModuleRegistry.get('SourceCode')?.getConstants().scriptURL;
  } catch {
    return null;
  }
  return scriptURL ? new URL(scriptURL.startsWith('/') ? `file://${scriptURL}` : scriptURL).toString() : null;
}
