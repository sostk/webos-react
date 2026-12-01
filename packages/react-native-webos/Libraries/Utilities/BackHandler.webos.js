// BackHandler for webOS: the remote's BACK key arrives as 'hardwareBackPress'. When no handler
// consumes it, the app exits (webOS convention for BACK at an app's root).
import {setEventInitTimeStamp} from '../../src/private/webapis/dom/events/internals/EventInternals';
import RCTDeviceEventEmitter from '../EventEmitter/RCTDeviceEventEmitter';
import * as TurboModuleRegistry from '../TurboModule/TurboModuleRegistry';
import {HardwareBackPressEvent} from './HardwareBackPressEvent';

const NativeWebOSApp = TurboModuleRegistry.get('WebOSApp');
const _subscriptions = [];

RCTDeviceEventEmitter.addListener('hardwareBackPress', function (nativeEvent) {
  const options = {};
  if (nativeEvent?.timeStamp != null) setEventInitTimeStamp(options, nativeEvent.timeStamp);
  const event = new HardwareBackPressEvent(options);
  for (let i = _subscriptions.length - 1; i >= 0; i--) {
    if (_subscriptions[i]?.(event)) return;
  }
  BackHandler.exitApp();
});

const BackHandler = {
  exitApp() {
    NativeWebOSApp?.exitApp();
  },
  addEventListener(eventName, handler) {
    if (_subscriptions.indexOf(handler) === -1) _subscriptions.push(handler);
    return {
      remove() {
        const i = _subscriptions.indexOf(handler);
        if (i !== -1) _subscriptions.splice(i, 1);
      },
    };
  },
};

export default BackHandler;
