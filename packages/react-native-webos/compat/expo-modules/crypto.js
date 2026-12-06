// expo-crypto's and expo-secure-store's native modules on webOS.
//
// ExpoCrypto: digests by the TV's OpenSSL (WebOSApp.digest: MD4, MD5, SHA-1, SHA-256, SHA-384,
// SHA-512; not MD2), random bytes and UUIDs from crypto.getRandomValues (/dev/urandom).
// ExpoCryptoAES: its classes exist (expo-crypto subclasses them when it loads), AES itself is
// not available.
// ExpoSecureStore: values in a file in the app's private data directory (other apps cannot read
// it), kept across restarts and updates. Not encrypted: webOS has no keychain for apps.
import {TurboModuleRegistry} from 'react-native';
import {directories, dirname, encodeBase64, fs, toPath, unavailable} from './common';

const makeModule = (name, members) => {
  const m = new globalThis.expo.NativeModule();
  m.__expo_module_name__ = name;
  return Object.assign(m, members);
};

export function encodeUtf8(text) {
  const out = new Uint8Array(text.length * 3);
  let n = 0;
  for (let i = 0; i < text.length; i++) {
    let c = text.charCodeAt(i);
    if (c >= 0xd800 && c < 0xdc00 && i + 1 < text.length) {
      const d = text.charCodeAt(i + 1);
      if (d >= 0xdc00 && d < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00); i++; }
    }
    if (c >= 0xd800 && c < 0xe000) c = 0xfffd; // a lone surrogate
    if (c < 0x80) out[n++] = c;
    else if (c < 0x800) { out[n++] = 0xc0 | (c >> 6); out[n++] = 0x80 | (c & 63); }
    else if (c < 0x10000) { out[n++] = 0xe0 | (c >> 12); out[n++] = 0x80 | ((c >> 6) & 63); out[n++] = 0x80 | (c & 63); }
    else {
      out[n++] = 0xf0 | (c >> 18); out[n++] = 0x80 | ((c >> 12) & 63);
      out[n++] = 0x80 | ((c >> 6) & 63); out[n++] = 0x80 | (c & 63);
    }
  }
  return out.subarray(0, n);
}

// the digest of bytes (a typed array) as a new Uint8Array
function digestBytes(algorithm, bytes) {
  const app = TurboModuleRegistry.get('WebOSApp');
  if (!app?.digest) throw unavailable('ExpoCrypto', 'digest');
  const output = new ArrayBuffer(64);
  const size = app.digest(algorithm, bytes.buffer, bytes.byteOffset, bytes.byteLength, output);
  return new Uint8Array(output, 0, size);
}

const hex = bytes => Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');

export function ExpoCrypto() {
  return makeModule('ExpoCrypto', {
    async digestStringAsync(algorithm, data, options) {
      const digest = digestBytes(algorithm, encodeUtf8(String(data)));
      return options?.encoding === 'base64' ? encodeBase64(digest) : hex(digest);
    },
    digestString(algorithm, data, options) {
      const digest = digestBytes(algorithm, encodeUtf8(String(data)));
      return options?.encoding === 'base64' ? encodeBase64(digest) : hex(digest);
    },
    // digest(algorithm, output, data): writes the digest into output (a Uint8Array of its length)
    digest(algorithm, output, data) {
      const bytes = ArrayBuffer.isView(data) ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength)
        : new Uint8Array(data);
      output.set(digestBytes(algorithm, bytes).subarray(0, output.length));
    },
    getRandomValues(array) {
      // crypto.getRandomValues takes at most 65536 bytes at a time
      const bytes = new Uint8Array(array.buffer, array.byteOffset, array.byteLength);
      for (let at = 0; at < bytes.length; at += 65536) globalThis.crypto.getRandomValues(bytes.subarray(at, at + 65536));
      return array;
    },
    getRandomBase64String(length) {
      return encodeBase64(globalThis.crypto.getRandomValues(new Uint8Array(length)));
    },
    randomUUID: () => globalThis.crypto.randomUUID(),
  });
}

export function ExpoCryptoAES() {
  const fail = method => Promise.reject(unavailable('ExpoCryptoAES', method));
  class EncryptionKey {
    static generate() { return fail('EncryptionKey.generate'); }
    static import() { return fail('EncryptionKey.import'); }
    bytes() { return fail('EncryptionKey.bytes'); }
    encoded() { return fail('EncryptionKey.encoded'); }
  }
  class SealedData {
    static fromParts() { throw unavailable('ExpoCryptoAES', 'SealedData.fromParts'); }
    static fromCombined() { throw unavailable('ExpoCryptoAES', 'SealedData.fromCombined'); }
  }
  return makeModule('ExpoCryptoAES', {
    EncryptionKey,
    SealedData,
    encryptAsync: () => fail('encryptAsync'),
    decryptAsync: () => fail('decryptAsync'),
  });
}

export function ExpoSecureStore() {
  // <app data>/secure-store.json: {"<service>\u0000<key>": value}; the data directory is the
  // documents directory's parent (documents are the app's own files: they stay apart)
  const file = () => `${dirname(toPath(directories.document).replace(/\/$/, ''))}/secure-store.json`;
  let values = null;
  const load = () => {
    if (values) return values;
    values = {};
    try {
      if (fs().info(file()).exists) values = JSON.parse(fs().readText(file())) ?? {};
    } catch (e) {
      console.warn(`expo-secure-store: ${file()} unreadable, starting empty (${e?.message ?? e})`);
    }
    return values;
  };
  const save = () => {
    const path = file(), temp = `${path}.new`;
    fs().writeText(temp, JSON.stringify(values), false);
    fs().move(temp, path);
  };
  const slot = (key, options) => `${options?.keychainService ?? ''}\u0000${key}`;
  const check = options => {
    if (options?.requireAuthentication) throw unavailable('ExpoSecureStore', 'requireAuthentication');
  };
  const get = (key, options) => { check(options); return load()[slot(key, options)] ?? null; };
  const set = (value, key, options) => {
    check(options);
    load()[slot(key, options)] = String(value);
    save();
  };
  const remove = (key, options) => {
    if (!(slot(key, options) in load())) return;
    delete values[slot(key, options)];
    save();
  };
  return makeModule('ExpoSecureStore', {
    AFTER_FIRST_UNLOCK: 0,
    AFTER_FIRST_UNLOCK_THIS_DEVICE_ONLY: 1,
    ALWAYS: 2,
    WHEN_PASSCODE_SET_THIS_DEVICE_ONLY: 3,
    ALWAYS_THIS_DEVICE_ONLY: 4,
    WHEN_UNLOCKED: 5,
    WHEN_UNLOCKED_THIS_DEVICE_ONLY: 6,
    getValueWithKeyAsync: async (key, options) => get(key, options),
    getValueWithKeySync: (key, options) => get(key, options),
    setValueWithKeyAsync: async (value, key, options) => set(value, key, options),
    setValueWithKeySync: (value, key, options) => set(value, key, options),
    deleteValueWithKeyAsync: async (key, options) => remove(key, options),
    deleteValueWithKeySync: (key, options) => remove(key, options),
    canUseBiometricAuthentication: () => false,
  });
}
