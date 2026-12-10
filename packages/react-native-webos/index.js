// JS APIs of the React Native webOS runtime.
import {useEffect, useState} from 'react';
import {DeviceEventEmitter, Platform, TurboModuleRegistry} from 'react-native';

const NativeLuna = TurboModuleRegistry.get('WebOSLuna');

/** True when running inside the native webOS runtime. */
export const isWebOS = NativeLuna != null;

/** webOS release (e.g. "6.5.3"), or null outside webOS. */
export const webOSVersion = isWebOS ? Platform.constants.osVersion : null;

/** The remote's keys as web key codes (TV events' keyCode). */
export const Keys = Object.freeze({
  LEFT: 37, UP: 38, RIGHT: 39, DOWN: 40, OK: 13, BACK: 461,
  RED: 403, GREEN: 404, YELLOW: 405, BLUE: 406,
  PLAY: 415, PAUSE: 19, PLAY_PAUSE: 179, STOP: 413, REWIND: 412, FAST_FORWARD: 417,
  NEXT: 176, PREVIOUS: 177, CHANNEL_UP: 427, CHANNEL_DOWN: 428, INFO: 457,
});

export {TVEventHandler, LegacyTVEventHandler, useTVEventHandler} from './tvEvents';

export {Luna} from './luna';
export {default as dgram} from './dgram';
import {Luna} from './luna';
export {default as Video} from './Video';
export {activateKeepAwake, deactivateKeepAwake, useKeepAwake} from './keepAwake';
export {default as TVFocusGuideView} from './TVFocusGuideView';

const NativeWebOSApp = TurboModuleRegistry.get('WebOSApp');

/** The parameters the app was launched with (also the root component's `launchParams` prop). */
export function getLaunchParams() {
  try {
    return JSON.parse(NativeWebOSApp?.getLaunchParams?.() ?? '{}');
  } catch {
    return {};
  }
}

/**
 * The native crash that ended the app's last run, or null: {signal, name ('SIGSEGV'...), address,
 * time (ms since the epoch), pid, backtrace: [lines], log: [the last lines the run logged]}. Read
 * once: the record is removed when the app starts. (JS errors: ErrorUtils.setGlobalHandler, as on
 * the other platforms; a fatal one shows an error screen with Restart and Exit.)
 */
export function getPreviousCrash() {
  try {
    return JSON.parse(NativeWebOSApp?.getPreviousCrash?.() ?? 'null');
  } catch {
    return null;
  }
}

/**
 * Called when the app is launched again while it runs (a deep link from the launcher, voice
 * search, another app), with the new launch parameters. Needs "handlesRelaunch": true in
 * appinfo.json. Returns a subscription ({remove()}).
 */
export function addRelaunchListener(listener) {
  return DeviceEventEmitter.addListener('webosRelaunch', event => listener(event?.parameters ?? {}, event));
}

/**
 * Calls `listener(level, previous)` when the TV's memory level changes: 'normal', 'medium', 'low'
 * or 'critical'. On entering 'low' or 'critical' the app also gets AppState's 'memoryWarning' (and
 * the runtime frees image textures and runs the garbage collector): drop caches you can rebuild.
 * At 'low' the TV closes background apps; past 'critical', the one in front.
 */
export function addMemoryLevelListener(listener) {
  return DeviceEventEmitter.addListener('webosMemoryLevel', event => listener(event?.level, event?.previous));
}

/**
 * Opens another app (e.g. 'youtube.leanback.v4', 'com.webos.app.browser'), with launch parameters
 * if given (many apps take a deep link as `contentTarget`). Resolves when the app manager has
 * accepted it; rejects if the app is not installed. This app goes to the background.
 */
export function launchApp(appId, params) {
  return Luna.call('luna://com.webos.applicationManager/launch', params ? {id: appId, params} : {id: appId}).then(() => {});
}

/** Whether an app is installed (and can be launched). */
export function isAppInstalled(appId) {
  return Luna.call('luna://com.webos.applicationManager/getAppInfo', {id: appId}).then(
    reply => !!reply?.appInfo,
    () => false,
  );
}

/** Subscribes for the component's lifetime and returns the latest reply (or null). */
export function useLunaSubscription(uri, params) {
  const [reply, setReply] = useState(null);
  const key = JSON.stringify(params ?? {});
  useEffect(() => Luna.subscribe(uri, JSON.parse(key), setReply), [uri, key]);
  return reply;
}
