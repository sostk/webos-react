// JS APIs of the React Native webOS runtime.
import {useEffect, useState} from 'react';
import {DeviceEventEmitter, Platform, TurboModuleRegistry} from 'react-native';

const NativeLuna = TurboModuleRegistry.get('WebOSLuna');

/** True when running inside the native webOS runtime. */
export const isWebOS = NativeLuna != null;

/** webOS release (e.g. "6.5.3"), or null outside webOS. */
export const webOSVersion = isWebOS ? Platform.constants.Release : null;

/** Remote control key codes as delivered by webOS. */
export const Keys = Object.freeze({
  LEFT: 37, UP: 38, RIGHT: 39, DOWN: 40, OK: 13, BACK: 461,
  RED: 403, GREEN: 404, YELLOW: 405, BLUE: 406,
  PLAY: 415, PAUSE: 19, STOP: 413, REWIND: 412, FAST_FORWARD: 417,
});

/** The webOS service bus (luna-service2). */
export const Luna = {
  /** One request, one reply. Rejects when the service answers returnValue: false. */
  call(uri, params = {}) {
    if (!NativeLuna) return Promise.reject(new Error('Luna is only available on webOS'));
    return NativeLuna.call(uri, params);
  },
  /** Subscribes; `onReply(payload)` gets every reply. Returns an unsubscribe function. */
  subscribe(uri, params, onReply) {
    if (!NativeLuna) return () => {};
    const token = NativeLuna.subscribe(uri, params ?? {});
    const sub = DeviceEventEmitter.addListener('webosLunaReply', e => {
      if (e.token === token) onReply(e.payload);
    });
    return () => {
      sub.remove();
      NativeLuna.cancel(token);
    };
  },
};

/** Subscribes for the component's lifetime and returns the latest reply (or null). */
export function useLunaSubscription(uri, params) {
  const [reply, setReply] = useState(null);
  const key = JSON.stringify(params ?? {});
  useEffect(() => Luna.subscribe(uri, JSON.parse(key), setReply), [uri, key]);
  return reply;
}
