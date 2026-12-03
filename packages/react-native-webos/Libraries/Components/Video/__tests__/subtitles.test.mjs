// Subtitle parsing, HLS playlists, track choice: node --test (npm test at the repo root)
import * as S from '../subtitles.js';
import test from 'node:test';
import assert from 'node:assert/strict';

test('subtitles', () => {
  const vtt = `﻿WEBVTT\r\nX-TIMESTAMP-MAP=MPEGTS:900000,LOCAL:00:00:00.000\r\n\r\nNOTE a note\r\n\r\n1\r\n00:00:01.000 --> 00:00:03.500 align:start line:90%\r\n<v Bob>Hello <i>there</i> &amp; welcome</v>\r\nsecond <b>line</b>\r\n\r\n00:04.000 --> 00:05.000\r\nshort time\r\n`;
  const v = S.parseWebVTT(vtt);
  assert.deepEqual(v.timestampMap, {mpegts: 900000, local: 0});
  assert.equal(v.cues.length, 2);
  assert.equal(v.cues[0].start, 1); assert.equal(v.cues[0].end, 3.5);
  assert.deepEqual(v.cues[0].lines[0], [{text:'Hello ',italic:false,bold:false,underline:false},{text:'there',italic:true,bold:false,underline:false},{text:' & welcome',italic:false,bold:false,underline:false}]);
  assert.equal(v.cues[0].lines[1][1].bold, true);
  assert.equal(v.cues[1].start, 4);
  const srt = `1\n00:00:01,500 --> 00:00:02,000\n{\\an8}<font color="#fff">Top</font>\n\n2\n01:00:00,000 --> 01:00:01,000\nAn hour\n`;
  const s = S.parseSRT(srt);
  assert.equal(s.cues.length, 2); assert.equal(s.cues[0].start, 1.5); assert.equal(s.cues[0].lines[0][0].text, 'Top'); assert.equal(s.cues[1].start, 3600);
  assert.equal(S.resolveUrl('https://a.com/x/y/master.m3u8?t=1', 'subs/en.m3u8'), 'https://a.com/x/y/subs/en.m3u8');
  assert.equal(S.resolveUrl('https://a.com/x/y/master.m3u8', '../z.vtt'), 'https://a.com/x/z.vtt');
  assert.equal(S.resolveUrl('https://a.com/x/y/m.m3u8', '/abs.vtt'), 'https://a.com/abs.vtt');
  assert.equal(S.resolveUrl('https://a.com/x/m.m3u8', '//cdn.b/c.vtt'), 'https://cdn.b/c.vtt');
  const master = `#EXTM3U\n#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID="subs",NAME="English",DEFAULT=YES,AUTOSELECT=YES,FORCED=NO,LANGUAGE="en",URI="subtitles/eng/prog_index.m3u8"\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="a",NAME="x",URI="a.m3u8"\n#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID="subs",NAME="Français",LANGUAGE="fr",URI="subtitles/fra/prog_index.m3u8"\n`;
  const r = S.hlsSubtitleRenditions(master, 'https://h/b/master.m3u8');
  assert.equal(r.length, 2); assert.equal(r[0].uri, 'https://h/b/subtitles/eng/prog_index.m3u8'); assert.equal(r[0].isDefault, true); assert.equal(r[1].title, 'Français');
  const media = `#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXTINF:6.0,\nfileSequence0.webvtt\n#EXTINF:6.0,\nfileSequence1.webvtt\n#EXT-X-ENDLIST\n`;
  const m = S.hlsSegments(media, 'https://h/b/subtitles/eng/prog_index.m3u8');
  assert.equal(m.segments[1].start, 6); assert.equal(m.segments[1].uri, 'https://h/b/subtitles/eng/fileSequence1.webvtt'); assert.equal(m.ended, true);
  const tracks = [{title:'English',language:'en'},{title:'Deutsch',language:'de-DE',isDefault:true}];
  assert.equal(S.textTrackIndex(tracks, undefined, {enabled:false}), -1);
  assert.equal(S.textTrackIndex(tracks, undefined, {enabled:true, language:'deu'}), 1);
  assert.equal(S.textTrackIndex(tracks, undefined, {enabled:true, language:'jpn'}), 1);
  assert.equal(S.textTrackIndex(tracks, {type:'language', value:'de'}), 1);
  assert.equal(S.textTrackIndex(tracks, {type:'index', value:0}), 0);
  assert.equal(S.textTrackIndex(tracks, {type:'disabled'}), -1);
  const a = S.activeCues(v.cues, 3.4); assert.equal(a.active.length, 1); assert.equal(a.next, 3.5);
  const b = S.activeCues(v.cues, 3.6); assert.equal(b.active.length, 0); assert.equal(b.next, 4);
});
