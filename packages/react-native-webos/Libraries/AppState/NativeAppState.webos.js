// AppState on webOS. The runtime follows SDL's lifecycle events: 'background' when another app or
// Home takes the screen (the process keeps running; video isn't shown), 'active' when the app is
// back. An overlay such as the Settings panel only takes focus: AppState's 'blur'/'focus' events.
// Changes arrive as 'appStateDidChange' / 'appStateFocusChange' device events, as on Android.
import * as TurboModuleRegistry from '../TurboModule/TurboModuleRegistry';

const NativeWebOSApp = TurboModuleRegistry.get('WebOSApp');
const current = () => NativeWebOSApp?.getAppState?.() ?? 'active';

const NativeAppState = {
  getConstants: () => ({initialAppState: current()}),
  getCurrentAppState(success) {
    success({app_state: current()});
  },
  addListener() {},
  removeListeners() {},
};

export default NativeAppState;
