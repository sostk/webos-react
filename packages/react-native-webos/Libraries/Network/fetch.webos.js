// fetch on webOS: React Native's (whatwg-fetch), with bodies read as text (text(), json())
// decoded as UTF-8, as the Fetch standard does. whatwg-fetch reads a body as a Blob where the
// platform has a native Blob module (Android, iOS); without one it takes an ArrayBuffer and turns
// each byte into a character (Latin-1), which garbled every non-ASCII response here.
import {decodeUtf8} from 'react-native-webos/Libraries/Network/utf8';
import {fetch, Headers, Request, Response} from './fetch';

for (const C of [Response, Request]) {
  const text = C?.prototype?.text;
  if (typeof text !== 'function') continue;
  C.prototype.text = function () {
    if (!this._bodyArrayBuffer || this._bodyBlob) return text.call(this);
    if (this.bodyUsed) return Promise.reject(new TypeError('Already read'));
    this.bodyUsed = true;
    return Promise.resolve(decodeUtf8(new Uint8Array(this._bodyArrayBuffer)));
  };
}

export {fetch, Headers, Request, Response};
