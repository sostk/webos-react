import test from 'node:test';
import assert from 'node:assert/strict';

const saved = globalThis.TextDecoder;
delete globalThis.TextDecoder; // our decoder, not node's
const {decodeUtf8} = await import('../utf8.js');
const enc = s => new Uint8Array(Buffer.from(s, 'utf8'));

test('utf-8 decoding', () => {
  for (const s of ['plain ASCII', 'Café crème', '日本語の字幕', 'emoji 🎬 and 𝄞', '']) assert.equal(decodeUtf8(enc(s)), s);
  assert.equal(decodeUtf8(new Uint8Array([0xef, 0xbb, 0xbf, 0x41])), 'A'); // BOM dropped
  assert.equal(decodeUtf8(new Uint8Array([0x41, 0xc3])), 'A�');       // cut short
  assert.equal(decodeUtf8(new Uint8Array([0xe6, 0x41])), '�A');       // broken by an ASCII byte
  assert.equal(decodeUtf8(new Uint8Array([0xc0, 0xaf])), '��');  // overlong
  assert.equal(decodeUtf8(new Uint8Array([0xed, 0xa0, 0x80])), '���'); // a surrogate
  const big = 'é'.repeat(20000);
  assert.equal(decodeUtf8(enc(big)), big);
  // the same as the Encoding standard (node's TextDecoder) on random bytes
  for (let t = 0; t < 200; ++t) {
    const b = new Uint8Array(64).map(() => Math.floor(Math.random() * 256));
    assert.equal(decodeUtf8(b), new saved('utf-8').decode(b));
  }
});
