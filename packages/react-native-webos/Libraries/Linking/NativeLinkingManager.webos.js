// Linking on webOS.
//
// Incoming: webOS apps get deep links as launch parameters. LG's convention (launcher, voice
// search, the "contentTarget" of LG's content APIs) is a `contentTarget` string; `target` and `url`
// are accepted too. getInitialURL() reads them from the launch parameters, and a relaunch (the app
// opened again while running) with one emits Linking's 'url' event. Every relaunch, with all its
// parameters, also reaches react-native-webos's addRelaunchListener.
//
// Outgoing: openURL opens http(s) URLs in the TV's web browser.
import RCTDeviceEventEmitter from '../EventEmitter/RCTDeviceEventEmitter';
import * as TurboModuleRegistry from '../TurboModule/TurboModuleRegistry';

const NativeWebOSApp = TurboModuleRegistry.get('WebOSApp');
const NativeLuna = TurboModuleRegistry.get('WebOSLuna');

export function urlFromLaunchParams(params) {
  for (const key of ['contentTarget', 'target', 'url']) {
    if (typeof params?.[key] === 'string' && params[key] !== '') return params[key];
  }
  return null;
}

function launchParams() {
  try {
    return JSON.parse(NativeWebOSApp?.getLaunchParams?.() ?? '{}');
  } catch {
    return {};
  }
}

RCTDeviceEventEmitter.addListener('webosRelaunch', event => {
  const url = urlFromLaunchParams(event?.parameters);
  if (url) RCTDeviceEventEmitter.emit('url', {url});
});

const isWeb = url => /^https?:\/\//i.test(url);

function launch(id, params) {
  if (!NativeLuna) return Promise.reject(new Error('Linking needs the webOS runtime'));
  return NativeLuna.call('luna://com.webos.applicationManager/launch', params ? {id, params} : {id}).then(() => {});
}

const NativeLinkingManager = {
  getInitialURL: () => Promise.resolve(urlFromLaunchParams(launchParams())),
  canOpenURL: url => Promise.resolve(typeof url === 'string' && isWeb(url)),
  openURL(url) {
    if (typeof url !== 'string' || !isWeb(url)) {
      return Promise.reject(new Error(`Linking.openURL: only http(s) URLs open on webOS (the browser), not ${url}`));
    }
    return launch('com.webos.app.browser', {target: url});
  },
  openSettings: () => launch('com.palm.app.settings'),
  addListener() {},
  removeListeners() {},
};

export default NativeLinkingManager;
