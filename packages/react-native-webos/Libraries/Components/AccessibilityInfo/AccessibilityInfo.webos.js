// AccessibilityInfo for webOS: the TV's own accessibility settings (Settings > Accessibility),
// read and followed through com.webos.settingsservice, and announcements spoken by its TTS.
//   screen reader            Audio Guidance (option/audioGuidance)
//   high text contrast       High Contrast (option/highContrast)
//   grayscale                option/adjustments.blackAndWhite
//   invert colors            option/adjustments.colorInversion
//   reduce transparency      Menu Transparency off (option/menuTransparency)
// Bold text, reduce motion, darker system colors and cross-fade transitions have no TV setting:
// false. RN's version took the iOS path on webOS, where the native module is missing, so every
// query rejected. Each setting is subscribed to on its own (getSystemSettings fails the whole
// request for one unknown key, and older TVs lack some), the first time the module is used.
import type {HostInstance} from '../../../src/private/types/HostInstance';
import type {EventSubscription} from '../../vendor/emitter/EventEmitter';

import RCTDeviceEventEmitter from '../../EventEmitter/RCTDeviceEventEmitter';
import {sendAccessibilityEvent} from '../../ReactNative/RendererProxy';
import * as TurboModuleRegistry from '../../TurboModule/TurboModuleRegistry';
import legacySendAccessibilityEvent from './legacySendAccessibilityEvent';

const Luna = TurboModuleRegistry.get('WebOSLuna');
const PREFIX = 'webosAccessibility:';

type State = {
  screenReader: boolean,
  highContrast: boolean,
  grayscale: boolean,
  invertColors: boolean,
  reduceTransparency: boolean,
};
const state: State = {screenReader: false, highContrast: false, grayscale: false, invertColors: false, reduceTransparency: false};

// setting key -> the state it sets, and the events each change sends
const SOURCES = [
  {key: 'audioGuidance', read: s => ({screenReader: s.audioGuidance === 'on'})},
  {key: 'highContrast', read: s => ({highContrast: s.highContrast === 'on'})},
  {key: 'adjustments', read: s => ({grayscale: s.adjustments?.blackAndWhite === 'on', invertColors: s.adjustments?.colorInversion === 'on'})},
  {key: 'menuTransparency', read: s => ({reduceTransparency: s.menuTransparency === 'off'})},
];
const EVENTS: {[field: string]: Array<string>} = {
  screenReader: ['screenReaderChanged', 'change', 'accessibilityServiceChanged'],
  highContrast: ['highTextContrastChanged'],
  grayscale: ['grayscaleChanged'],
  invertColors: ['invertColorsChanged'],
  reduceTransparency: ['reduceTransparencyChanged'],
};

let ready: ?Promise<void> = null;
function start(): Promise<void> {
  if (ready) return ready;
  ready = new Promise(resolve => {
    if (!Luna) { resolve(); return; }
    let pending = SOURCES.length;
    const settled = () => { if (--pending === 0) resolve(); };
    for (const {key, read} of SOURCES) {
      let first = true;
      const token = Luna.subscribe('luna://com.webos.settingsservice/getSystemSettings', {category: 'option', keys: [key]});
      RCTDeviceEventEmitter.addListener('webosLunaReply', e => {
        if (e.token !== token) return;
        const settings = e.payload?.settings;
        if (settings && key in settings) {
          const next = read(settings);
          for (const field of Object.keys(next)) {
            if (state[field] === next[field]) continue;
            state[field] = next[field];
            if (!first) for (const name of EVENTS[field]) RCTDeviceEventEmitter.emit(PREFIX + name, next[field]);
          }
        }
        if (first) { first = false; settled(); } // the first reply, or an error (an older TV): false
      });
    }
    setTimeout(resolve, 3000); // a service that never answers doesn't hold the queries up
  });
  return ready;
}

const query = (field: $Keys<State>) => (): Promise<boolean> => start().then(() => state[field]);
const no = (): Promise<boolean> => Promise.resolve(false);

const AccessibilityInfo = {
  isBoldTextEnabled: no,
  isGrayscaleEnabled: query('grayscale'),
  isInvertColorsEnabled: query('invertColors'),
  isReduceMotionEnabled: no,
  isHighTextContrastEnabled: query('highContrast'),
  isDarkerSystemColorsEnabled: no,
  prefersCrossFadeTransitions: no,
  isReduceTransparencyEnabled: query('reduceTransparency'),
  /** Audio Guidance is on. */
  isScreenReaderEnabled: query('screenReader'),
  isAccessibilityServiceEnabled: query('screenReader'),

  addEventListener(eventName: string, handler: (...args: Array<any>) => void): EventSubscription {
    const known = Object.values(EVENTS).some(names => (names: any).includes(eventName)) || eventName === 'announcementFinished';
    if (!known) return {remove(): void {}};
    start();
    return RCTDeviceEventEmitter.addListener(PREFIX + eventName, handler);
  },

  setAccessibilityFocus(reactTag: number): void {
    legacySendAccessibilityEvent(reactTag, 'focus');
  },

  sendAccessibilityEvent(handle: HostInstance, eventType: 'click' | 'focus' | 'viewHoverEnter' | 'windowStateChange') {
    sendAccessibilityEvent(handle, eventType);
  },

  /** Spoken by the TV (com.webos.service.tts) while Audio Guidance is on, as a screen reader would. */
  announceForAccessibility(announcement: string): void {
    AccessibilityInfo.announceForAccessibilityWithOptions(announcement, {});
  },

  /** priority 'low' or queue: true waits for what is being spoken; otherwise it is interrupted. */
  announceForAccessibilityWithOptions(announcement: string, options: {queue?: boolean, priority?: 'low' | 'default' | 'high'}): void {
    start().then(() => {
      const finished = (success: boolean) =>
        RCTDeviceEventEmitter.emit(PREFIX + 'announcementFinished', {announcement, success});
      if (!state.screenReader || !Luna || !announcement) { finished(false); return; }
      const clear = !(options?.queue || options?.priority === 'low');
      Luna.call('luna://com.webos.service.tts/speak', {text: String(announcement), clear})
        .then(() => finished(true), e => { console.warn(`announceForAccessibility: ${e?.message ?? e}`); finished(false); });
    });
  },

  getRecommendedTimeoutMillis(originalTimeout: number): Promise<number> {
    return Promise.resolve(originalTimeout);
  },
};

export default AccessibilityInfo;
