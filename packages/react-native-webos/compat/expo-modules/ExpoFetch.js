// expo/fetch's native module ('ExpoFetchModule') on webOS, over the runtime's WebOSFetch: the response's
// body is read as it arrives. Expo's own JS (fetch, FetchResponse) runs on top. Cookies are the app's jar,
// shared with fetch (`credentials: 'omit'`: none sent or kept); Response.blob() needs expo-blob (the TV's
// React Native has no blob store).
import {DeviceEventEmitter, TurboModuleRegistry} from 'react-native';
import {decodeUtf8} from '../../Libraries/Network/utf8';
import {unavailable} from './common';
import './streams';

const Native = TurboModuleRegistry.get('WebOSFetch');

let nextId = 0;
const responses = new Map(); // id -> NativeResponse, until it ends or is cancelled
let listening = false;
function listen() {
  if (listening) return;
  listening = true;
  DeviceEventEmitter.addListener('webosFetch', e => responses.get(e.id)?._event(e));
}

export default function create() {
  const {NativeModule, SharedObject} = globalThis.expo;

  class NativeResponse extends SharedObject {
    _id = null;
    _meta = null; // the response event
    _chunks = []; // Uint8Arrays not read yet
    _streaming = false;
    _ended = false;
    _error = null;
    _waiting = []; // for the end: [resolve, reject]

    get bodyUsed() { return this._streaming; }
    get _rawHeaders() { return this._meta?.headers ?? []; }
    get status() { return this._meta?.status ?? -1; }
    get statusText() { return this._meta?.statusText ?? ''; }
    get url() { return this._meta?.url ?? ''; }
    get redirected() { return this._meta?.redirected ?? false; }

    // the body so far is emitted, then the rest as it comes; or returned, when all of it is here
    async startStreaming() {
      if (this._streaming) return null;
      this._streaming = true;
      if (this._error) throw this._error;
      if (this._ended) return new Uint8Array(this._all());
      const chunks = this._chunks;
      this._chunks = [];
      for (const chunk of chunks) this.emit('didReceiveResponseData', chunk);
      return null;
    }
    cancelStreaming() { this._cancel(); }
    // (not through arrayBuffer() for text(): Expo's FetchResponse overrides it)
    async arrayBuffer() { return this._body(); }
    async text() { return decodeUtf8(new Uint8Array(await this._body())); }
    async _body() {
      if (!this._ended) await new Promise((resolve, reject) => this._waiting.push([resolve, reject]));
      if (this._error) throw this._error;
      return this._all();
    }

    _all() {
      const chunks = this._chunks;
      this._chunks = [];
      if (chunks.length === 1) return chunks[0].buffer;
      const out = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0));
      let at = 0;
      for (const c of chunks) { out.set(c, at); at += c.length; }
      return out.buffer;
    }
    _take() {
      const size = Native.available(this._id);
      if (!size) return;
      const chunk = new Uint8Array(size);
      Native.take(this._id, chunk.buffer);
      if (this._streaming) this.emit('didReceiveResponseData', chunk);
      else this._chunks.push(chunk);
    }
    _start(url, {method, headers, redirect, credentials}, body) {
      listen();
      return new Promise((resolve, reject) => {
        this._started = {resolve, reject};
        const buffer = body && (body.byteLength === body.buffer.byteLength ? body.buffer
          : body.buffer.slice(body.byteOffset, body.byteOffset + body.byteLength));
        const id = ++nextId;
        Native.start(id, {url, method, redirect, credentials, headers: headers.map(([k, v]) => `${k}: ${v}`)}, buffer);
        this._id = id;
        responses.set(id, this);
      });
    }
    _event(e) {
      if (e.type === 'response') {
        const headers = [];
        for (let i = 0; i + 1 < e.headers.length; i += 2) headers.push([e.headers[i], e.headers[i + 1]]);
        this._meta = {...e, headers};
        this._started.resolve();
      } else if (e.type === 'data') {
        this._take();
      } else {
        this._take();
        this._end(e.error ? new Error(e.error) : null);
      }
    }
    _end(error) {
      if (this._ended) return;
      this._ended = true;
      this._error = error;
      responses.delete(this._id);
      if (error) this._started?.reject(error); // (no effect once it has responded)
      if (this._streaming) {
        if (error) this.emit('didFailWithError', error.message);
        else this.emit('didComplete');
      }
      for (const [resolve, reject] of this._waiting) error ? reject(error) : resolve();
      this._waiting = [];
      this.emit('readyForJSFinalization');
    }
    _cancel() {
      if (this._ended) return;
      if (this._id != null) Native.cancel(this._id);
      this._chunks = [];
      this._end(new Error('The operation was aborted.'));
    }
  }

  class NativeRequest extends SharedObject {
    constructor(response) {
      super();
      this._response = response;
    }
    async start(url, init, body) {
      if (!Native) throw unavailable('ExpoFetchModule', 'native module (this runtime has no WebOSFetch)');
      if (!/^https?:/i.test(url)) throw new Error(`Only http and https URLs can be fetched: ${url}`);
      await this._response._start(url, {method: 'GET', headers: [], ...init}, body);
      return this._response;
    }
    cancel() { this._response._cancel(); }
  }

  const module = new NativeModule();
  return Object.assign(module, {
    NativeResponse,
    NativeRequest,
    async unstable_createBlobData() { throw unavailable('ExpoFetchModule', 'Response.blob (add expo-blob)'); },
  });
}
