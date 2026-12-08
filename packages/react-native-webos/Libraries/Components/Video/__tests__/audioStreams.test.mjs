import assert from 'node:assert/strict';
import {test} from 'node:test';
import {streamAudioTracks, streamWithAudio, streamWithoutUnsupported} from '../audioStreams.js';

const HLS = `#EXTM3U
#EXT-X-MEDIA:TYPE=AUDIO,URI="en.m3u8",GROUP-ID="aac",LANGUAGE="en",NAME="English",DEFAULT=YES,AUTOSELECT=YES,CHANNELS="2"
#EXT-X-MEDIA:TYPE=AUDIO,URI="de.m3u8",GROUP-ID="aac",LANGUAGE="de",NAME="Deutsch",DEFAULT=NO,AUTOSELECT=YES
#EXT-X-MEDIA:TYPE=AUDIO,URI="en6.m3u8",GROUP-ID="ac3",LANGUAGE="en",NAME="English",CHANNELS="6"
#EXT-X-MEDIA:TYPE=SUBTITLES,URI="s.m3u8",GROUP-ID="subs",LANGUAGE="en",NAME="English"
#EXT-X-STREAM-INF:BANDWIDTH=1,AUDIO="aac",CODECS="avc1,mp4a"
v1.m3u8?x=1
#EXT-X-STREAM-INF:BANDWIDTH=2,AUDIO="ac3"
v2.m3u8
`;
test('HLS: tracks, one per language and name', () => {
  assert.deepEqual(streamAudioTracks(HLS).map(t => [t.index, t.language, t.title, t.channels]), [[0, 'en', 'English', 2], [1, 'de', 'Deutsch', 0]]);
  assert.deepEqual(streamAudioTracks('#EXTM3U\n#EXTINF:4,\na.ts\n'), []);
});
test('HLS: one track, the variants that have it, absolute URLs', () => {
  const out = streamWithAudio(HLS, 'https://a.b/c/master.m3u8', streamAudioTracks(HLS)[1]);
  assert.equal(out, `#EXTM3U
#EXT-X-MEDIA:TYPE=AUDIO,URI="https://a.b/c/de.m3u8",GROUP-ID="aac",LANGUAGE="de",NAME="Deutsch",DEFAULT=YES,AUTOSELECT=YES
#EXT-X-MEDIA:TYPE=SUBTITLES,URI="https://a.b/c/s.m3u8",GROUP-ID="subs",LANGUAGE="en",NAME="English"
#EXT-X-STREAM-INF:BANDWIDTH=1,AUDIO="aac",CODECS="avc1,mp4a"
https://a.b/c/v1.m3u8?x=1
`);
});
test('HLS: a track inside the video segments (no URI)', () => {
  const t = '#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="a",LANGUAGE="en",NAME="1",AUTOSELECT=YES,DEFAULT=YES\n#EXT-X-STREAM-INF:BANDWIDTH=1,AUDIO="a"\nv.m3u8\n';
  assert.match(streamWithAudio(t, 'https://a.b/m.m3u8', streamAudioTracks(t)[0]), /NAME="1",DEFAULT=YES,AUTOSELECT=YES\n/);
});

const DASH = `<?xml version="1.0"?><MPD type="static"><Period>
<AdaptationSet contentType="video"><Representation id="v"><BaseURL>v.mp4</BaseURL></Representation></AdaptationSet>
<AdaptationSet contentType="audio" lang="en"><Representation id="e" codecs="mp4a.40.2"><BaseURL>en.mp4</BaseURL></Representation></AdaptationSet>
<AdaptationSet lang="de" mimeType="audio/mp4"><Representation id="d"/></AdaptationSet>
</Period></MPD>`;
test('DASH: tracks, and one of them', () => {
  const tracks = streamAudioTracks(DASH);
  assert.deepEqual(tracks.map(t => [t.language, t.codec]), [['en', 'mp4a.40.2'], ['de', '']]);
  const out = streamWithAudio(DASH, 'https://a.b/c/x.mpd?t=1', tracks[1]);
  assert.match(out, /<MPD type="static"><BaseURL>https:\/\/a\.b\/c\/<\/BaseURL>/);
  assert.match(out, /id="v"/);
  assert.match(out, /lang="de"/);
  assert.doesNotMatch(out, /lang="en"/);
});
test('DASH: the MPD\'s own BaseURL; live is left alone', () => {
  const based = DASH.replace('<Period>', '<BaseURL>media/?a=1&amp;b=2</BaseURL><Period>');
  assert.match(streamWithAudio(based, 'https://a.b/c/x.mpd', streamAudioTracks(based)[0]), /<BaseURL>https:\/\/a\.b\/c\/media\/\?a=1&amp;b=2<\/BaseURL>/);
  assert.deepEqual(streamAudioTracks(DASH.replace('static', 'dynamic')), []);
});

test('DASH: VP9 and Opus versions are left out where there are others, and WebVTT in MP4', () => {
  const set = (type, lang, codecs) => `<AdaptationSet contentType="${type}"${lang ? ` lang="${lang}"` : ''}><Representation codecs="${codecs}"/></AdaptationSet>`;
  const mpd = (...sets) => `<MPD type="static"><Period>${sets.join('')}</Period></MPD>`;
  const avc = set('video', '', 'avc1.4d400c'), vp9 = set('video', '', 'vp09.00.10.08'), aac = set('audio', 'en', 'mp4a.40.2');
  const opus = set('audio', 'en', 'opus'), opusDe = set('audio', 'de', 'opus'), text = set('text', 'en', 'wvtt');
  assert.equal(streamWithoutUnsupported(mpd(avc, vp9, aac, opus, opusDe, text)), mpd(avc, aac, opusDe));
  assert.equal(streamWithoutUnsupported(mpd(avc, aac, text)), mpd(avc, aac));
  assert.equal(streamWithoutUnsupported(mpd(avc, aac)), null);
  assert.equal(streamWithoutUnsupported(mpd(vp9, opus)), null);
  assert.equal(streamWithoutUnsupported(mpd(avc, vp9).replace('static', 'dynamic')), null);
  assert.match(streamWithAudio(mpd(avc, aac), 'https://a.com/d/m.mpd?x', null), /<BaseURL>https:\/\/a\.com\/d\/<\/BaseURL>.*avc1.*mp4a/);
});
