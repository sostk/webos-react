// Helpers for the Expo modules on webOS: file:// URIs <-> paths, base64, MIME types, downloads.
import {DeviceEventEmitter, TurboModuleRegistry} from 'react-native';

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

// --- downloads and uploads: the runtime moves the bytes between the file and the server ---
let nextTransfer = 0;
const transfers = new Map(); // id -> {onProgress, resolve}
let listening = false;

// {id, done: Promise<{bytes, error, cancelled, status, headers, body}>} (never rejects)
function transfer(options, onProgress) {
  if (!listening) {
    listening = true;
    DeviceEventEmitter.addListener('webosFileTransfer', e => {
      const t = transfers.get(e.id);
      if (!t) return;
      if (!e.done) return t.onProgress?.(e.bytes, e.total);
      transfers.delete(e.id);
      const headers = {};
      for (let i = 0; i + 1 < e.headers.length; i += 2) {
        const k = e.headers[i].toLowerCase();
        headers[k] = headers[k] === undefined ? e.headers[i + 1] : `${headers[k]}, ${e.headers[i + 1]}`;
      }
      t.resolve({...e, headers});
    });
  }
  const id = ++nextTransfer;
  const done = new Promise(resolve => transfers.set(id, {onProgress, resolve}));
  const {headers, ...rest} = options;
  try {
    fs().transfer(id, {...rest, headers: Object.entries(headers ?? {}).filter(([, v]) => v != null).map(([k, v]) => `${k}: ${v}`)});
  } catch (e) {
    transfers.delete(id);
    throw e;
  }
  return {id, done};
}

const cancelled = () => Object.assign(new Error('The operation was cancelled'), {code: 'ERR_CANCELLED'});
const typeOf = headers => headers['content-type']?.split(';')[0] ?? null;

/**
 * GET url into a file. to: a path, or (headers, status) => path, asked once the whole body is here (until
 * then it is a .part file in the cache). {done, cancel(), pause()}: done resolves to {path, status, headers,
 * mimeType, size}, or null once paused; pause() to {resumeData}, or null when there is nothing to resume.
 */
export function startDownload(url, to, {headers, method, onProgress, resumeData} = {}) {
  const directory = `${toPath(directories.cache)}/rnwebos-downloads`;
  fs().makeDirectory(directory, true);
  let saved = null;
  try { saved = JSON.parse(resumeData); } catch {}
  // (without a validator the server's file may have changed since: from the start)
  const from = saved?.validator && /^[\w-]+\.part$/.test(saved.part ?? '') ? saved : null;
  const part = from?.part ?? `${Date.now().toString(36)}-${Math.random().toString(36).slice(2)}.part`;
  const path = `${directory}/${part}`;
  if (!from && /^[\w-]+\.part$/.test(saved?.part ?? '')) fs().remove(`${directory}/${saved.part}`);
  let current = null, stop = null; // stop: 'cancel' | 'pause'
  const go = resume => {
    current = transfer({url, method: method ?? 'GET', path, headers, resume: !!resume, validator: resume ? from.validator : ''}, onProgress);
    return current.done;
  };
  let validator = from?.validator;
  const done = (async () => {
    let r = await go(from);
    if (from && r.status === 416 && !stop) r = await go(null); // nothing after what we have: the whole of it again
    if (r.error && !(r.cancelled && stop === 'pause')) {
      fs().remove(path);
      throw r.cancelled ? cancelled() : new Error(`Download failed: ${r.error}`);
    }
    if (r.status === 200 || r.status === 206) {
      const tag = r.headers.etag && !r.headers.etag.startsWith('W/') ? r.headers.etag : null;
      validator = tag ?? r.headers['last-modified'] ?? (r.status === 206 ? validator : null);
    }
    if (r.error) return null; // paused
    if (from && r.status >= 400) throw new Error(`Download failed with status ${r.status}`); // what we have stays, to resume again
    try {
      const target = typeof to === 'function' ? to(r.headers, r.status) : to;
      if (target) fs().move(path, target);
      else fs().remove(path);
      return {path: target, status: r.status, headers: r.headers, mimeType: typeOf(r.headers), size: r.bytes};
    } catch (e) {
      fs().remove(path);
      throw e;
    }
  })();
  const end = how => {
    stop = how;
    fs().cancelTransfer(current.id);
  };
  return {
    done,
    cancel: () => end('cancel'),
    async pause() {
      end('pause');
      const r = await done.catch(() => undefined);
      return r === null ? {resumeData: JSON.stringify({part, validator: validator ?? null})} : null;
    },
  };
}

export const download = (url, to, options) => startDownload(url, to, options).done;

/** The file at path to url: {done, cancel()}; done resolves to {body, status, headers, mimeType}. */
export function startUpload(url, path, {headers, httpMethod, uploadType, fieldName, mimeType: type, parameters, onProgress} = {}) {
  const t = transfer({upload: true, url, path, headers, method: (httpMethod ?? 'POST').toUpperCase(),
    multipart: uploadType === 1 || uploadType === 'multipart', fieldName: fieldName || basename(path), mimeType: type || mimeType(path),
    fields: Object.entries(parameters ?? {}).flatMap(([k, v]) => [k, String(v)])}, onProgress);
  return {
    done: t.done.then(r => {
      if (r.error) throw r.cancelled ? cancelled() : new Error(`Upload failed: ${r.error}`);
      return {body: r.body, status: r.status, headers: r.headers, mimeType: typeOf(r.headers)};
    }),
    cancel: () => fs().cancelTransfer(t.id),
  };
}

// the file name a download names itself (Content-Disposition, else the URL's last part)
export function downloadName(url, headers) {
  const decoded = text => { try { return decodeURIComponent(text); } catch { return text; } };
  const cd = headers?.['content-disposition'];
  const m = cd && (/filename\*=(?:UTF-8'')?([^;]+)/i.exec(cd) ?? /filename="?([^";]+)"?/i.exec(cd));
  const last = url.split(/[?#]/)[0].split('/').filter(Boolean).pop();
  const name = decoded((m ? m[1].trim() : last) || '').split(/[/\\\0]/).pop(); // a name, not a path
  return !name || name === '.' || name === '..' ? 'download' : name;
}
