// expo-crypto's and expo-secure-store's native modules on webOS.
//
// ExpoCrypto: digests by the TV's OpenSSL (WebOSApp.digest: MD4, MD5, SHA-1, SHA-256, SHA-384,
// SHA-512; not MD2), random bytes and UUIDs from crypto.getRandomValues (/dev/urandom).
// ExpoCryptoAES: AES-GCM (keys of 128, 192 or 256 bits) by the TV's OpenSSL (WebOSApp.aesGcm).
// ExpoSecureStore: values in a file in the app's private data directory (other apps cannot read
// it), kept across restarts and updates. Not encrypted: webOS has no keychain for apps.
import {TurboModuleRegistry} from 'react-native';
import {decodeBase64, directories, dirname, encodeBase64, fs, toPath, unavailable} from './common';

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

// AES-GCM as expo-crypto's native modules do it (the layout of its web module, the errors of its
// Android one): the cipher is the TV's libcrypto (WebOSApp.aesGcm). String inputs are base64.
const coded = (code, message) => Object.assign(new Error(message), {code});
const bytesOf = input => {
  if (typeof input === 'string') return decodeBase64(input);
  if (input instanceof ArrayBuffer) return new Uint8Array(input);
  if (ArrayBuffer.isView(input)) return new Uint8Array(input.buffer, input.byteOffset, input.byteLength);
  throw new TypeError('Expected a base64 string, an ArrayBuffer or a typed array');
};
const copyBuffer = bytes => bytes.slice().buffer; // an ArrayBuffer of exactly these bytes
function fromHex(text) {
  if (text.length % 2 || /[^0-9a-f]/i.test(text)) throw coded('ERR_CRYPTO_AES', 'Invalid hex string');
  const out = new Uint8Array(text.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(text.substr(i * 2, 2), 16);
  return out;
}
function aesGcm(encrypt, key, iv, aad, input, tagLength) {
  const app = TurboModuleRegistry.get('WebOSApp');
  if (!app?.aesGcm) throw unavailable('ExpoCryptoAES', 'AES-GCM');
  const output = new ArrayBuffer(Math.max(1, encrypt ? input.length + tagLength : input.length - tagLength));
  const size = app.aesGcm(encrypt, copyBuffer(key), copyBuffer(iv), aad ? copyBuffer(aad) : null,
    copyBuffer(input), tagLength, output);
  return size < 0 ? null : new Uint8Array(output, 0, size);
}

export function ExpoCryptoAES() {
  const keys = new WeakMap(); // EncryptionKey -> its bytes
  class EncryptionKey {
    static async generate(size = 256) {
      if (![128, 192, 256].includes(size)) throw coded('ERR_CRYPTO_AES', `Invalid key size: ${size}`);
      const key = new this();
      keys.set(key, globalThis.crypto.getRandomValues(new Uint8Array(size / 8)));
      return key;
    }
    static async import(input, encoding) {
      let bytes;
      if (typeof input === 'string') {
        if (!encoding) throw coded('ERR_CRYPTO_AES', "'encoding' argument must be provided for string input");
        bytes = encoding === 'base64' ? decodeBase64(input) : fromHex(input);
      } else {
        bytes = bytesOf(input).slice();
      }
      if (![16, 24, 32].includes(bytes.length)) {
        throw coded('ERR_CRYPTO_AES', `EncryptionKey cannot be created from bytes of length '${bytes.length}'`);
      }
      const key = new this();
      keys.set(key, bytes);
      return key;
    }
    get size() { return (keys.get(this)?.length ?? 0) * 8; }
    async bytes() { return keys.get(this).slice(); }
    async encoded(encoding) {
      const bytes = keys.get(this);
      return encoding === 'base64' ? encodeBase64(bytes) : hex(bytes);
    }
  }
  const parts = new WeakMap(); // SealedData -> {bytes: iv + ciphertext + tag, ivLength, tagLength}
  const out = (bytes, encoding) => (encoding === 'base64' ? encodeBase64(bytes) : bytes.slice());
  class SealedData {
    static fromCombined(combined, config) {
      const bytes = bytesOf(combined).slice();
      const {ivLength = 12, tagLength = 16} = config ?? {};
      if (bytes.length < ivLength + tagLength) throw coded('ERR_CRYPTO_AES', 'Invalid SealedData config');
      const data = new this();
      parts.set(data, {bytes, ivLength, tagLength});
      return data;
    }
    static fromParts(iv, ciphertext, tag) {
      const ivBytes = bytesOf(iv), text = bytesOf(ciphertext);
      const tagBytes = tag == null || typeof tag === 'number' ? new Uint8Array(0) : bytesOf(tag);
      const tagLength = typeof tag === 'number' ? tag : tagBytes.length || 16;
      const bytes = new Uint8Array(ivBytes.length + text.length + tagBytes.length);
      bytes.set(ivBytes);
      bytes.set(text, ivBytes.length);
      bytes.set(tagBytes, ivBytes.length + text.length);
      return this.fromCombined(bytes, {ivLength: ivBytes.length, tagLength});
    }
    get ivSize() { return parts.get(this).ivLength; }
    get tagSize() { return parts.get(this).tagLength; }
    get combinedSize() { return parts.get(this).bytes.length; }
    async iv(encoding) { const p = parts.get(this); return out(p.bytes.subarray(0, p.ivLength), encoding); }
    async tag(encoding) { const p = parts.get(this); return out(p.bytes.subarray(p.bytes.length - p.tagLength), encoding); }
    async combined(encoding) { return out(parts.get(this).bytes, encoding); }
    async ciphertext(options) {
      const p = parts.get(this);
      const end = options?.includeTag ? p.bytes.length : p.bytes.length - p.tagLength;
      return out(p.bytes.subarray(p.ivLength, end), options?.encoding);
    }
  }
  const keyBytes = key => {
    const bytes = keys.get(key);
    if (!bytes) throw coded('ERR_CRYPTO_AES', 'Not an EncryptionKey');
    return bytes;
  };
  return makeModule('ExpoCryptoAES', {
    EncryptionKey,
    SealedData,
    generateKey: size => EncryptionKey.generate(size),
    importKey: (input, encoding) => EncryptionKey.import(input, encoding),
    async encryptAsync(plaintext, key, options) {
      const {nonce = 12, tagLength = 16, additionalData} = options ?? {};
      try {
        const iv = typeof nonce === 'number' ? globalThis.crypto.getRandomValues(new Uint8Array(nonce)) : bytesOf(nonce);
        const sealed = aesGcm(true, keyBytes(key), iv, additionalData ? bytesOf(additionalData) : null,
          bytesOf(plaintext), tagLength);
        return SealedData.fromParts(iv, sealed, tagLength);
      } catch (e) {
        throw coded('ERR_CRYPTO_AES', `AES encryption failed: ${e?.message ?? e}`);
      }
    },
    async decryptAsync(sealedData, key, options) {
      const p = parts.get(sealedData);
      if (!p) throw coded('ERR_CRYPTO_AES', 'AES decryption failed: not a SealedData');
      let plain;
      try {
        plain = aesGcm(false, keyBytes(key), p.bytes.subarray(0, p.ivLength),
          options?.additionalData ? bytesOf(options.additionalData) : null, p.bytes.subarray(p.ivLength), p.tagLength);
      } catch (e) {
        throw coded('ERR_CRYPTO_AES', `AES decryption failed: ${e?.message ?? e}`);
      }
      if (!plain) throw coded('ERR_CRYPTO_AES', 'AES decryption failed: the data or key is wrong (tag mismatch)');
      return options?.output === 'base64' ? encodeBase64(plain) : plain.slice();
    },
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
