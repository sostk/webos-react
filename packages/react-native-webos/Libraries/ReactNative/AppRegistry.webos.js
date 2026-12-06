// react-native/Libraries/ReactNative/AppRegistry.js for webOS: the same, except that the runtime's
// app ("App") is the app registered as "main" when there is no "App": Expo's registerRootComponent
// registers its root component as "main".
import registerCallableModule from '../Core/registerCallableModule';
import {AppRegistry} from './AppRegistry';

function runApplication(appKey, appParameters, displayMode) {
  if (appKey === 'App') {
    const keys = AppRegistry.getAppKeys();
    if (!keys.includes('App') && keys.includes('main')) appKey = 'main';
  }
  return AppRegistry.runApplication(appKey, appParameters, displayMode);
}

const WebOSAppRegistry = {...AppRegistry, runApplication};
global.RN$AppRegistry = WebOSAppRegistry;
registerCallableModule('AppRegistry', WebOSAppRegistry);

export {WebOSAppRegistry as AppRegistry};
