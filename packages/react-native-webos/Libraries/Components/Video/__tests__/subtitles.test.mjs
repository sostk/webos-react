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

test('cue placement', () => {
  const v = S.parseWebVTT('WEBVTT\n\n00:01.000 --> 00:02.000 align:start line:90%\nA\n\n00:01.000 --> 00:02.000\nB\n\n00:01.000 --> 00:02.000 line:0 position:10% size:40% align:left\nC\n\n00:01.000 --> 00:02.000 line:-1\nD\n');
  assert.deepEqual(v.cues[0].layout, {line: {percent: 90}, position: null, size: 100, align: 'left'});
  assert.equal(v.cues[1].layout, undefined);            // the default: no layout
  assert.deepEqual(v.cues[2].layout, {line: {index: 0}, position: 10, size: 40, align: 'left'});
  assert.equal(v.cues[3].layout, undefined);            // line:-1 is the default bottom line
  const s = S.parseSRT('1\n00:00:01,000 --> 00:00:02,000\n{\\an8}Top\n\n2\n00:00:03,000 --> 00:00:04,000\n{\\an1}Bottom left\n');
  assert.deepEqual(s.cues[0].layout, {line: {index: 0}, position: null, size: 100, align: 'center'});
  assert.equal(s.cues[0].lines[0][0].text, 'Top');
  assert.deepEqual(s.cues[1].layout, {line: null, position: null, size: 100, align: 'left'});
  const area = {width: 1000, height: 500};
  // top line, 40% wide, left edge at 10%
  assert.deepEqual(S.cueBox(v.cues[2].layout, area, 60, 50), {left: 100, top: 0, width: 400, textAlign: 'left'});
  // 90% down, kept inside: a 60 px box can't start below 440
  assert.equal(S.cueBox(v.cues[0].layout, area, 60, 50).top, 440);
  // centred at position 50%, 2nd line from the bottom
  assert.deepEqual(S.cueBox({line: {index: -2}, position: 50, size: 20, align: 'center'}, area, 50, 50),
    {left: 400, top: 400, width: 200, textAlign: 'center'});
  assert.equal(S.cueBox({line: {middle: true}, position: null, size: 100, align: 'center'}, area, 100, 50).top, 200);
  // right-aligned at 100%: right edge at the area's
  assert.equal(S.cueBox({line: null, position: null, size: 30, align: 'right'}, area, 50, 50).left, 700);
});

test('live HLS subtitles: the playlist is fetched again, new segments follow', async () => {
  const seg = n => `WEBVTT\n\n00:00:${String(n * 6 + 1).padStart(2, '0')}.000 --> 00:00:${String(n * 6 + 2).padStart(2, '0')}.000\ncue ${n}\n`;
  const playlist = (first, n, end = false) => `#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXT-X-MEDIA-SEQUENCE:${first}\n` +
    Array.from({length: n}, (_, i) => `#EXTINF:6.0,\ns${first + i}.vtt\n`).join('') + (end ? '#EXT-X-ENDLIST\n' : '');
  let pl = playlist(0, 2);
  const fetched = [];
  const files = uri => uri.endsWith('.m3u8') ? pl : seg(Number(/s(\d+)\.vtt/.exec(uri)[1]));
  const timers = [];
  const flush = () => new Promise(r => setImmediate(r));
  let cues = [];
  const loader = S.createCueLoader({uri: 'https://h/live/subs.m3u8', format: 'hls'}, c => { cues = c; }, e => { throw e; }, {
    fetchText: async uri => { fetched.push(uri.replace('https://h/live/', '')); return files(uri); },
    setTimeout: (f, ms) => { timers.push({f, ms}); return timers.length; }, clearTimeout: () => {},
  });
  await flush(); await flush();
  assert.equal(timers.length, 1); assert.equal(timers[0].ms, 6000);     // live: again in a target duration
  assert.deepEqual(cues.map(c => c.lines[0][0].text), ['cue 0', 'cue 1']);
  pl = playlist(1, 3);                                                   // slid on: s1 s2 s3
  loader.want(13); timers.shift().f(); await flush(); await flush();
  assert.deepEqual(cues.map(c => c.start), [1, 7, 13, 19]);              // s2 and s3 (within 60 s ahead)
  assert.equal(fetched.filter(u => u === 's1.vtt').length, 1);           // not fetched twice
  pl = playlist(6, 1, true);                                             // skipped s4, s5 (a stall); ended
  loader.want(37); timers.shift().f(); await flush(); await flush();
  assert.equal(timers.length, 0);                                        // ended: no more refreshes
  assert.ok(fetched.includes('s6.vtt'));
  loader.cancel();
});

test("the TV's caption style", () => {
  assert.deepEqual(S.captionStyle({captionStyle: 'auto', captionTextColor: 'red'}), {});
  assert.deepEqual(S.captionStyle({captionStyle: 'manual', captionSize: 'large', captionTextColor: 'yellow',
    captionTextOpacity: 'solid', captionBgColor: 'blue', captionBgOpacity: 'translucent'}),
    {fontScale: 1.3, color: 'rgba(255,255,0,1)', backgroundColor: 'rgba(0,0,255,0.5)'});
  assert.equal(S.captionStyle({captionStyle: 'manual', captionBgOpacity: 'transparent'}).backgroundColor, 'rgba(0,0,0,0)');
  assert.deepEqual(S.captionStyle({captionStyle: 'manual', captionEdgeType: 'uniform', captionEdgeColor: 'red',
    captionTextOpacity: 'translucent'}).edge, {type: 'uniform', color: 'rgba(255,0,0,0.5)'});
  assert.equal(S.captionStyle({captionStyle: 'manual', captionEdgeType: 'none'}).edge, undefined);
  assert.equal(S.captionStyle({captionStyle: 'manual', captionFont: 'font6'}).fontFamily, 'cursive');
  assert.equal(S.captionStyle({captionStyle: 'manual', captionFont: 'font0'}).fontFamily, undefined);
});

test('caption edges', () => {
  const black = 'rgba(0,0,0,1)';
  assert.deepEqual(S.captionEdge(undefined, 40), {shadows: [], copies: []});
  const outline = S.captionEdge({type: 'uniform', color: black}, 40);
  assert.equal(outline.copies.length, 8);
  assert.deepEqual(outline.copies[0], {dx: -2, dy: -2});
  assert.equal(outline.color, black);
  assert.deepEqual(S.captionEdge({type: 'left_drop_shadow', color: black}, 45).shadows, [{dx: -3, dy: 3, radius: 3, color: black}]);
  assert.equal(S.captionEdge({type: 'right_drop_shadow', color: black}, 45).shadows[0].dx, 3);
  const raised = S.captionEdge({type: 'raised', color: black}, 50).shadows;
  assert.deepEqual(raised.map(s => [s.dx, s.color]), [[-2, 'rgba(255,255,255,1)'], [2, black]]);
  const depressed = S.captionEdge({type: 'depressed', color: black}, 50).shadows;
  assert.deepEqual(depressed.map(s => [s.dx, s.color]), [[-2, black], [2, 'rgba(255,255,255,1)']]);
});

test('vertical cues', () => {
  const area = {width: 1000, height: 500};
  const rl = S.cueLayout('vertical:rl');
  assert.equal(rl.vertical, 'rl');
  // the right edge, centred down the full height
  assert.deepEqual(S.verticalCueBox(rl, area, 100, 50), {left: 900, top: 0, height: 500, align: 'center'});
  // lr, one column in, the top half from the top
  assert.deepEqual(S.verticalCueBox(S.cueLayout('vertical:lr line:1 size:50% align:start'), area, 100, 50),
    {left: 50, top: 0, height: 250, align: 'left'});
  // rl at 10% from the right, ending at 80% down
  assert.deepEqual(S.verticalCueBox(S.cueLayout('vertical:rl line:10% position:80% size:40% align:end'), area, 100, 50),
    {left: 800, top: 200, height: 200, align: 'right'});
  assert.equal(S.cueLayout('vertical:sideways'), null);
  const cols = S.verticalColumns([[{text: '字幕', bold: true}], [{text: 'ab'}]]);
  assert.deepEqual(cols, [[[{text: '字', bold: true}], [{text: '幕', bold: true}]], [[{text: 'a'}], [{text: 'b'}]]]);
});
