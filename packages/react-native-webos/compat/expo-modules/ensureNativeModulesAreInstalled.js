// expo-modules-core's ensureNativeModulesAreInstalled on webOS: there is no native Expo module
// system, so globalThis.expo is Expo's own JS one (its web polyfill: EventEmitter, NativeModule,
// SharedObject, SharedRef) and its modules are react-native-webos's (./index.js), by the names
// Expo's packages ask for. Expo's JS for those packages then runs unchanged.
// Swapped in for expo-modules-core/build/ensureNativeModulesAreInstalled(.native).js by react-native-webos/metro.
import {installExpoGlobalPolyfill} from 'expo-modules-core/src/polyfill/dangerous-internal';
import {installModules} from './index';

export function ensureNativeModulesAreInstalled() {
  if (globalThis.expo?.__webos) return;
  installExpoGlobalPolyfill();
  installModules(globalThis.expo);
}
