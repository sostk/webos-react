// Helpers for the Expo modules on webOS: file:// URIs <-> paths, base64, MIME types, downloads.
import {TurboModuleRegistry} from 'react-native';

export const NativeFS = TurboModuleRegistry.get('WebOSFileSystem');
const DIRS = NativeFS?.getConstants() ?? {};

export function unavailable(module, method) {
  const e = new Error(`The method or property ${module}.${method} is not available on webos`);
  e.code = 'ERR_UNAVAILABLE';
  return e;
}

export function fs() {
  if (!NativeFS) throw unavailable('FileSystem', 'native module (this runtime has no WebOSFileSystem)');
  return NativeFS;
}

// file:///a/b%20c -> /a/b c; a relative path is the app's (as React Native's asset paths)
export function toPath(uri) {
  if (uri && typeof uri === 'object') uri = uri.uri;
  if (typeof uri !== 'string' || !uri) throw new TypeError(`Not a file URI: ${uri}`);
  let p = uri;
  if (p.startsWith('file://')) p = p.slice(7);
  else if (/^[a-z][a-z0-9+.-]*:/i.test(p)) throw new Error(`Only file:// URIs are supported on webos: ${uri}`);
  try { p = decodeURIComponent(p); } catch {}
  if (!p.startsWith('/')) p = (DIRS.bundleDirectory ?? '/') + p;
  return p.length > 1 ? p.replace(/\/+$/, '') : p;
}

export function toUri(path, directory = false) {
  const enc = path.replace(/[^A-Za-z0-9\-._~!$&'()*+,;=:@/]/g, c => encodeURIComponent(c));
  return `file://${enc}${directory && !enc.endsWith('/') ? '/' : ''}`;
}

export const directories = {
  document: DIRS.documentDirectory ? toUri(DIRS.documentDirectory, true) : null,
  cache: DIRS.cacheDirectory ? toUri(DIRS.cacheDirectory, true) : null,
  bundle: DIRS.bundleDirectory ? toUri(DIRS.bundleDirectory, true) : null,
};

export const basename = p => p.slice(p.lastIndexOf('/') + 1);
export const dirname = p => p.slice(0, Math.max(1, p.lastIndexOf('/')));

const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
export function encodeBase64(bytes) {
  let out = '';
  for (let i = 0; i < bytes.length; i += 3) {
    const a = bytes[i], b = bytes[i + 1], c = bytes[i + 2];
    out += B64[a >> 2] + B64[((a & 3) << 4) | ((b ?? 0) >> 4)] +
      (b === undefined ? '=' : B64[((b & 15) << 2) | ((c ?? 0) >> 6)]) + (c === undefined ? '=' : B64[c & 63]);
  }
  return out;
}
export function decodeBase64(text) {
  const s = text.replace(/[^A-Za-z0-9+/_-]/g, '');
  const out = new Uint8Array(Math.floor((s.length * 3) / 4));
  let n = 0, acc = 0, bits = 0;
  for (let i = 0; i < s.length; i++) {
    const ch = s[i] === '-' ? '+' : s[i] === '_' ? '/' : s[i];
    acc = (acc << 6) | B64.indexOf(ch);
    bits += 6;
    if (bits >= 8) { bits -= 8; out[n++] = (acc >> bits) & 255; }
  }
  return out.subarray(0, n);
}

// an ArrayBuffer holding exactly these bytes (a view's own range)
export function bufferOf(data) {
  if (data instanceof ArrayBuffer) return data;
  if (ArrayBuffer.isView(data)) {
    return data.byteOffset === 0 && data.byteLength === data.buffer.byteLength ? data.buffer
      : data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength);
  }
  throw new TypeError('Expected a string, an ArrayBuffer or a typed array');
}

export function readBytes(path, offset = 0, length) {
  const info = fs().info(path);
  if (!info.exists || info.isDirectory) throw new Error(`File '${path}' does not exist`);
  const size = Math.max(0, Math.min(length ?? Infinity, info.size - offset));
  const buffer = new ArrayBuffer(size);
  const got = fs().readInto(path, buffer, offset);
  return new Uint8Array(buffer, 0, got);
}

const MIME = {txt: 'text/plain', html: 'text/html', htm: 'text/html', css: 'text/css', csv: 'text/csv', xml: 'application/xml',
  js: 'text/javascript', json: 'application/json', pdf: 'application/pdf', zip: 'application/zip', gz: 'application/gzip',
  png: 'image/png', jpg: 'image/jpeg', jpeg: 'image/jpeg', gif: 'image/gif', webp: 'image/webp', svg: 'image/svg+xml',
  bmp: 'image/bmp', ico: 'image/x-icon', mp3: 'audio/mpeg', aac: 'audio/aac', wav: 'audio/wav', ogg: 'audio/ogg',
  mp4: 'video/mp4', m4v: 'video/mp4', mkv: 'video/x-matroska', webm: 'video/webm', ts: 'video/mp2t', m3u8: 'application/vnd.apple.mpegurl',
  mpd: 'application/dash+xml', vtt: 'text/vtt', srt: 'application/x-subrip', ttf: 'font/ttf', otf: 'font/otf', woff: 'font/woff', woff2: 'font/woff2'};
export function mimeType(path) {
  const ext = /\.([A-Za-z0-9]+)$/.exec(path)?.[1]?.toLowerCase();
  return (ext && MIME[ext]) || 'application/octet-stream';
}

// GET url into a file: to is a path, or (headers, status) => path (or null: not written).
// {path, status, headers, mimeType, size}. The body is held in memory once (no streaming).
export async function download(url, to, {headers, method} = {}) {
  const res = await fetch(url, {headers, method});
  const hs = {};
  res.headers?.forEach?.((v, k) => { hs[k.toLowerCase()] = v; });
  const data = await res.arrayBuffer();
  const path = typeof to === 'function' ? to(hs, res.status) : to;
  if (path) fs().writeBytes(path, data, false);
  return {path, status: res.status, headers: hs, mimeType: hs['content-type']?.split(';')[0] ?? null, size: data.byteLength};
}

// the file name a download names itself (Content-Disposition, else the URL's last part)
export function downloadName(url, headers) {
  const cd = headers?.['content-disposition'];
  const m = cd && (/filename\*=(?:UTF-8'')?([^;]+)/i.exec(cd) ?? /filename="?([^";]+)"?/i.exec(cd));
  if (m) try { return decodeURIComponent(m[1].trim()); } catch { return m[1].trim(); }
  const last = url.split(/[?#]/)[0].split('/').filter(Boolean).pop();
  try { return decodeURIComponent(last || 'download'); } catch { return last || 'download'; }
}
