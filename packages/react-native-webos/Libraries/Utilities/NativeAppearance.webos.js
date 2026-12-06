// Appearance's native module on webOS: the TV's UI is dark, so the colour scheme is 'dark' (iOS
// and Android always report one; React Native's Appearance would give null without a module, and
// apps index their themes with it). setColorScheme('light' | 'dark') overrides it for the app,
// 'unspecified' goes back to the TV's; each change emits 'appearanceChanged'.
import RCTDeviceEventEmitter from '../EventEmitter/RCTDeviceEventEmitter';

const SYSTEM = 'dark';
let override = null;

const NativeAppearance = {
  getColorScheme: () => override ?? SYSTEM,
  setColorScheme(scheme) {
    const before = override ?? SYSTEM;
    override = scheme === 'light' || scheme === 'dark' ? scheme : null;
    const after = override ?? SYSTEM;
    if (after !== before) RCTDeviceEventEmitter.emit('appearanceChanged', {colorScheme: after});
  },
  addListener() {},
  removeListeners() {},
};

export default NativeAppearance;
