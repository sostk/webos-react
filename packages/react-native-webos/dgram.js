// Datagram (UDP) sockets: Node's dgram API, over the runtime's WebOSUdp module. For finding a
// server on the LAN (a broadcast and its answers), Wake-on-LAN, SSDP...
//
//   import {dgram} from 'react-native-webos-core';
//   const socket = dgram.createSocket('udp4');
//   socket.on('message', (msg, rinfo) => console.log(msg.toString(), rinfo.address));
//   socket.bind(() => { socket.setBroadcast(true); socket.send('who is there?', 7359, '255.255.255.255'); });
//   socket.close();
//
// Also what 'react-native-udp' gives on webOS (react-native-webos/metro swaps it in).
// Differences from Node: messages are Uint8Arrays (toString('utf8' | 'hex' | 'base64') as a
// Buffer's); no connect(), cluster or signal options; errors thrown by the TV (EADDRINUSE...) are
// given to the callback, or as an 'error' event.
import {DeviceEventEmitter, TurboModuleRegistry} from 'react-native';

const Native = TurboModuleRegistry.get('WebOSUdp');
const sockets = new Map(); // id -> Socket
let subscription = null;

const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
function toBase64(bytes) {
  let s = '';
  for (let i = 0; i < bytes.length; i += 3) {
    const n = (bytes[i] << 16) | ((bytes[i + 1] ?? 0) << 8) | (bytes[i + 2] ?? 0);
    s += B64[(n >> 18) & 63] + B64[(n >> 12) & 63] + (i + 1 < bytes.length ? B64[(n >> 6) & 63] : '=') + (i + 2 < bytes.length ? B64[n & 63] : '=');
  }
  return s;
}
function fromBase64(s) {
  const out = [];
  let acc = 0, bits = 0;
  for (const c of s) {
    const v = B64.indexOf(c);
    if (v < 0) continue;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) { bits -= 8; out.push((acc >> bits) & 255); }
  }
  return out;
}
function utf8(s) {
  const out = [];
  for (const ch of String(s)) {
    let c = ch.codePointAt(0);
    if (c < 0x80) out.push(c);
    else if (c < 0x800) out.push(0xc0 | (c >> 6), 0x80 | (c & 63));
    else if (c < 0x10000) out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
    else out.push(0xf0 | (c >> 18), 0x80 | ((c >> 12) & 63), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
  }
  return out;
}
function fromUtf8(bytes) {
  let s = '';
  for (let i = 0; i < bytes.length;) {
    const b = bytes[i];
    const n = b < 0x80 ? 1 : b >= 0xf0 ? 4 : b >= 0xe0 ? 3 : b >= 0xc0 ? 2 : 1;
    let c = n === 1 ? b : b & (0xff >> (n + 1));
    for (let k = 1; k < n; k++) c = (c << 6) | ((bytes[i + k] ?? 0) & 63);
    s += String.fromCodePoint(n > 1 && c < 0x80 ? 0xfffd : c);
    i += n;
  }
  return s;
}

// a received datagram: its bytes, readable as a Buffer is
class Message extends Uint8Array {
  toString(encoding = 'utf8') {
    if (encoding === 'hex') return Array.from(this, b => b.toString(16).padStart(2, '0')).join('');
    if (encoding === 'base64') return toBase64(this);
    if (encoding === 'latin1' || encoding === 'binary' || encoding === 'ascii') return String.fromCharCode(...this);
    return fromUtf8(this);
  }
}

// a message to send (a string, bytes, or a list of them) -> its bytes
function bytesOf(msg) {
  if (Array.isArray(msg) && msg.some(m => typeof m === 'string' || ArrayBuffer.isView(m))) return msg.flatMap(m => bytesOf(m));
  if (typeof msg === 'string') return utf8(msg);
  if (msg instanceof ArrayBuffer) return Array.from(new Uint8Array(msg));
  if (ArrayBuffer.isView(msg)) return Array.from(new Uint8Array(msg.buffer, msg.byteOffset, msg.byteLength));
  if (Array.isArray(msg)) return msg;
  throw new TypeError('ERR_INVALID_ARG_TYPE: a message is a string, an array of bytes or a Uint8Array');
}

function listen() {
  if (subscription) return;
  subscription = DeviceEventEmitter.addListener('webosUdp', e => {
    const s = sockets.get(e.id);
    if (!s) return;
    if (e.error) s.emit('error', new Error(e.error));
    else s.emit('message', Message.from(fromBase64(e.data)), {address: e.address, port: e.port, family: e.family, size: Math.floor(e.data.length * 3 / 4)});
  });
}

class Socket {
  constructor(type, listener) {
    if (!Native) throw new Error('dgram is not available: the runtime has no UDP sockets (it predates them)');
    this.type = type;
    this._listeners = {};
    this._id = Native.create(type);
    this._address = null;
    sockets.set(this._id, this);
    listen();
    if (listener) this.on('message', listener);
  }
  on(event, fn) { (this._listeners[event] ??= []).push(fn); return this; }
  addListener(event, fn) { return this.on(event, fn); }
  once(event, fn) { const once = (...a) => { this.off(event, once); fn(...a); }; return this.on(event, once); }
  off(event, fn) { this._listeners[event] = (this._listeners[event] ?? []).filter(f => f !== fn); return this; }
  removeListener(event, fn) { return this.off(event, fn); }
  removeAllListeners(event) { if (event) delete this._listeners[event]; else this._listeners = {}; return this; }
  emit(event, ...args) {
    const fns = this._listeners[event] ?? [];
    if (event === 'error' && !fns.length) { console.warn(`dgram: ${args[0]?.message}`); return false; }
    fns.slice().forEach(fn => fn(...args));
    return fns.length > 0;
  }
  // a native call; a failure goes to the callback, else to 'error'
  _do(what, callback) {
    try {
      return what();
    } catch (e) {
      const error = new Error(e.message);
      error.code = String(e.message).split(':')[0];
      if (callback) setTimeout(() => callback(error), 0);
      else setTimeout(() => this.emit('error', error), 0);
      return undefined;
    }
  }
  _running() {
    if (this._id == null) throw new Error('ERR_SOCKET_DGRAM_NOT_RUNNING: the socket is closed');
  }
  // bind(port?, address?, callback?) or bind({port, address, exclusive}, callback?)
  bind(...args) {
    this._running();
    const callback = typeof args[args.length - 1] === 'function' ? args.pop() : null;
    const o = typeof args[0] === 'object' && args[0] ? args[0] : {port: args[0], address: args[1]};
    const reuse = o.reuseAddr ?? o.exclusive === false;
    const at = this._do(() => Native.bind(this._id, Number(o.port) || 0, o.address ?? '', !!reuse));
    if (at) {
      this._address = at;
      setTimeout(() => { callback?.(); this.emit('listening'); }, 0);
    }
    return this;
  }
  // send(msg, port, address?, callback?) or send(msg, offset, length, port, address?, callback?)
  send(msg, ...args) {
    this._running();
    const callback = typeof args[args.length - 1] === 'function' ? args.pop() : null;
    let bytes = bytesOf(msg);
    if (args.length >= 3 && typeof args[2] === 'number') {
      const [offset, length] = args.splice(0, 2);
      bytes = bytes.slice(offset, offset + length);
    }
    const [port, address] = args;
    const before = this._address;
    const ok = this._do(() => { Native.send(this._id, toBase64(bytes), Number(port), address ?? ''); return true; }, callback);
    if (ok) {
      if (!before) { this._address = {address: this.type === 'udp6' ? '::' : '0.0.0.0', port: 0, family: this.type === 'udp6' ? 'IPv6' : 'IPv4'}; this.emit('listening'); }
      if (callback) setTimeout(() => callback(null, bytes.length), 0);
    }
  }
  address() {
    if (!this._address) throw new Error('ERR_SOCKET_DGRAM_NOT_RUNNING: the socket is not bound');
    return this._address;
  }
  setBroadcast(on) { this._running(); Native.setBroadcast(this._id, !!on); }
  setTTL(ttl) { this._running(); Native.setTTL(this._id, ttl); return ttl; }
  setMulticastTTL(ttl) { this._running(); Native.setMulticastTTL(this._id, ttl); return ttl; }
  addMembership(group, iface) { this._running(); Native.addMembership(this._id, group, iface ?? ''); }
  dropMembership(group, iface) { this._running(); Native.dropMembership(this._id, group, iface ?? ''); }
  setMulticastLoopback(on) { return on; }
  ref() { return this; }
  unref() { return this; }
  close(callback) {
    if (this._id == null) return this;
    Native.close(this._id);
    sockets.delete(this._id);
    this._id = null;
    setTimeout(() => { callback?.(); this.emit('close'); }, 0);
    return this;
  }
}

// createSocket('udp4' | 'udp6' | {type}, onMessage?)
export function createSocket(type, listener) {
  return new Socket(typeof type === 'object' && type ? type.type ?? 'udp4' : type ?? 'udp4', listener);
}
export {Socket};
export default {createSocket, Socket};
