// UTF-8 bytes -> string, as the Encoding standard decodes them (WHATWG "UTF-8 decode"): a leading
// byte order mark is dropped, each malformed sequence becomes one U+FFFD. Used by fetch.webos.js;
// TextDecoder when the engine has one.
export function decodeUtf8(bytes) {
  if (typeof TextDecoder === 'function') return new TextDecoder('utf-8').decode(bytes);
  const out = [];
  let chunk = '';
  let i = bytes[0] === 0xef && bytes[1] === 0xbb && bytes[2] === 0xbf ? 3 : 0;
  const n = bytes.length;
  while (i < n) {
    const b = bytes[i];
    let cp = 0xfffd, need = 0, lo = 0x80, hi = 0xbf;
    if (b < 0x80) { cp = b; i += 1; }
    else {
      if (b >= 0xc2 && b <= 0xdf) { need = 1; cp = b & 0x1f; }
      else if (b >= 0xe0 && b <= 0xef) { need = 2; cp = b & 0x0f; if (b === 0xe0) lo = 0xa0; if (b === 0xed) hi = 0x9f; }
      else if (b >= 0xf0 && b <= 0xf4) { need = 3; cp = b & 0x07; if (b === 0xf0) lo = 0x90; if (b === 0xf4) hi = 0x8f; }
      i += 1;
      if (need === 0) cp = 0xfffd;
      for (let k = 0; k < need; ++k) {
        const c = bytes[i];
        if (i >= n || c < lo || c > hi) { cp = 0xfffd; break; } // (the byte that broke it starts the next)
        cp = (cp << 6) | (c & 0x3f);
        lo = 0x80; hi = 0xbf;
        i += 1;
      }
    }
    chunk += cp > 0xffff
      ? String.fromCharCode(0xd800 + ((cp - 0x10000) >> 10), 0xdc00 + ((cp - 0x10000) & 0x3ff))
      : String.fromCharCode(cp);
    if (chunk.length > 8192) { out.push(chunk); chunk = ''; }
  }
  out.push(chunk);
  return out.join('');
}
