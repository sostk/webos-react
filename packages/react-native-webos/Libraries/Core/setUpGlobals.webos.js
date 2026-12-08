// react-native/Libraries/Core/setUpGlobals.js for webOS: the same globals, plus
// crypto.getRandomValues (uuid, nanoid, crypto libraries), from the TV's /dev/urandom.
'use strict';

if (globalThis.window === undefined) {
  Object.defineProperty(globalThis, 'window', {value: globalThis, configurable: false, enumerable: true, writable: false});
}
if (globalThis.self === undefined) {
  globalThis.self = globalThis;
}
global.process = global.process || {};
global.process.env = global.process.env || {};
if (!global.process.env.NODE_ENV) {
  global.process.env.NODE_ENV = __DEV__ ? 'development' : 'production';
}

if (globalThis.crypto?.getRandomValues === undefined) {
  const INTEGER_ARRAYS = [Int8Array, Uint8Array, Uint8ClampedArray, Int16Array, Uint16Array, Int32Array, Uint32Array,
    typeof BigInt64Array !== 'undefined' ? BigInt64Array : null, typeof BigUint64Array !== 'undefined' ? BigUint64Array : null];
  let native = null;
  const getRandomValues = array => {
    // as the Web Crypto API: integer typed arrays only, at most 65536 bytes
    if (!INTEGER_ARRAYS.some(T => T && array instanceof T)) {
      const e = new TypeError('crypto.getRandomValues: the argument must be an integer typed array');
      e.name = 'TypeMismatchError';
      throw e;
    }
    if (array.byteLength > 65536) {
      const e = new Error(`crypto.getRandomValues: ${array.byteLength} bytes asked, at most 65536`);
      e.name = 'QuotaExceededError';
      throw e;
    }
    native ??= require('../TurboModule/TurboModuleRegistry').get('WebOSApp');
    if (!native?.fillRandom) throw new Error('crypto.getRandomValues: not available (no WebOSApp module)');
    native.fillRandom(array.buffer, array.byteOffset, array.byteLength);
    return array;
  };
  const randomUUID = () => {
    const b = getRandomValues(new Uint8Array(16));
    b[6] = (b[6] & 0x0f) | 0x40; // version 4
    b[8] = (b[8] & 0x3f) | 0x80; // variant 10
    const h = Array.from(b, x => x.toString(16).padStart(2, '0')).join('');
    return `${h.slice(0, 8)}-${h.slice(8, 12)}-${h.slice(12, 16)}-${h.slice(16, 20)}-${h.slice(20)}`;
  };
  globalThis.crypto = {...(globalThis.crypto ?? {}), getRandomValues, randomUUID};
}

// Intl.PluralRules, RelativeTimeFormat, ListFormat and Locale (Hermes has none), from the TV's ICU
require('react-native-webos-core/intl').install();
