// The Expo modules react-native-webos answers, by the native module names Expo's packages ask
// requireNativeModule() for. Each is made on first use. A name not here is missing, as it would
// be in an app built without that package: Expo's JS reports it.
import ExpoAudio from './ExpoAudio';
import ExpoFetchModule from './ExpoFetch';
import ExponentFileSystem from './ExponentFileSystem';
import ExpoSQLite from './ExpoSQLite';
import ExpoVideo from './ExpoVideo';
import {ExpoCrypto, ExpoCryptoAES, ExpoSecureStore} from './crypto';
import FileSystem from './FileSystem';
import * as M from './modules';

const MODULES = {
  ExponentConstants: M.ExponentConstants,
  ExpoFontLoader: M.ExpoFontLoader,
  ExpoAsset: M.ExpoAsset,
  ExpoKeepAwake: M.ExpoKeepAwake,
  ExpoLocalization: M.ExpoLocalization,
  ExpoDevice: M.ExpoDevice,
  ExpoApplication: M.ExpoApplication,
  ExpoHaptics: M.ExpoHaptics,
  ExpoScreenOrientation: M.ExpoScreenOrientation,
  ExpoLinking: M.ExpoLinking,
  ExpoWebBrowser: M.ExpoWebBrowser,
  ExpoSystemUI: M.ExpoSystemUI,
  ExpoSplashScreen: M.ExpoSplashScreen,
  FileSystem,
  ExponentFileSystem,
  ExpoFetchModule,
  ExpoVideo,
  ExpoAudio,
  ExpoCrypto,
  ExpoCryptoAES,
  ExpoSecureStore,
  ExpoSQLite,
};

export function installModules(expo) {
  expo.__webos = true;
  expo.reloadAppAsync = M.reloadAppAsync;
  expo.getViewConfig = () => null;
  const modules = expo.modules ?? (expo.modules = {});
  for (const [name, make] of Object.entries(MODULES)) {
    if (name in modules) continue;
    Object.defineProperty(modules, name, {
      configurable: true,
      enumerable: true,
      get() {
        const value = make();
        Object.defineProperty(modules, name, {value, configurable: true, enumerable: true, writable: true});
        return value;
      },
    });
  }
}
