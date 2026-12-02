// The webOS service bus (luna-service2), via the runtime's WebOSLuna TurboModule.
import {DeviceEventEmitter, TurboModuleRegistry} from 'react-native';

const NativeLuna = TurboModuleRegistry.get('WebOSLuna');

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

