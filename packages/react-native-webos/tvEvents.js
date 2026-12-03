// The remote's keys as react-native-tvos delivers them, so TV code written for it runs here:
//
//   useTVEventHandler(evt => {
//     if (evt.eventType === 'playPause' || evt.eventType === 'play') player.play();
//   });
//
// evt: {eventType, eventKeyAction (0 down, 1 up), keyCode (the web key code, see Keys), repeat}.
// Event types: up, down, left, right, select (after focus has moved / the item was pressed),
// play, pause, playPause, stop, rewind, fastForward, next, previous, red, green, yellow, blue,
// channelUp, channelDown, info. BACK goes to BackHandler. Nothing arrives while a TextInput is
// edited or an Alert is open.
import {useEffect, useRef} from 'react';
import {DeviceEventEmitter} from 'react-native';

const EVENT = 'onHWKeyEvent';

export const TVEventHandler = {
  /** Calls `listener(evt)` for every key event; returns a subscription ({remove()}). */
  addListener(listener) {
    return DeviceEventEmitter.addListener(EVENT, listener);
  },
};

// The older react-native-tvos form: new TVEventHandler(); h.enable(component, (cmp, evt) => {}); h.disable()
export class LegacyTVEventHandler {
  enable(component, callback) {
    this.disable();
    this._subscription = DeviceEventEmitter.addListener(EVENT, evt => callback(component, evt));
  }
  disable() {
    this._subscription?.remove();
    this._subscription = null;
  }
}

/** Calls `handler(evt)` for every key event while the component is mounted. */
export function useTVEventHandler(handler) {
  const latest = useRef(handler);
  latest.current = handler;
  useEffect(() => {
    const sub = DeviceEventEmitter.addListener(EVENT, evt => latest.current?.(evt));
    return () => sub.remove();
  }, []);
}
