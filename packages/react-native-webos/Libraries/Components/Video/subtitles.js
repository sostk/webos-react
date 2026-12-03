// Subtitles for <Video>: WebVTT and SRT files, and the WebVTT subtitle renditions of an HLS stream.
// LG's media pipeline doesn't report an HLS stream's subtitles to apps (webOS 6.5: no subtitle
// tracks, no subtitle events), so they are fetched and parsed here and drawn as text by Video.js.
//
// A cue: {start, end, lines: [[{text, italic, bold, underline}, ...], ...]} (seconds, lines of runs).

// "01:02:03.456", "02:03.456", "00:02:03,456" (SRT) -> seconds; NaN if malformed
export function parseTimestamp(s) {
  const m = /^\s*(?:(\d+):)?(\d{1,2}):(\d{1,2})[.,](\d{1,3})/.exec(s);
  if (!m) return NaN;
  return (Number(m[1] ?? 0) * 3600) + Number(m[2]) * 60 + Number(m[3]) + Number(m[4].padEnd(3, '0')) / 1000;
}

const ENTITIES = {amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", nbsp: ' ', lrm: '‎', rlm: '‏'};
function decodeEntities(s) {
  return s.replace(/&(#x[0-9a-f]+|#\d+|[a-z]+);/gi, (all, e) => {
    if (e[0] === '#') {
      const code = e[1] === 'x' || e[1] === 'X' ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10);
      return Number.isFinite(code) ? String.fromCodePoint(code) : all;
    }
    return ENTITIES[e.toLowerCase()] ?? all;
  });
}

// A cue's text -> lines of styled runs. <i>, <b>, <u> are kept; other tags (<c.x>, <v Name>,
// <font>, <ruby>, timestamps) and ASS overrides like {\an8} are dropped.
export function cueLines(text) {
  const lines = [];
  for (const raw of text.replace(/\{\\[^}]*\}/g, '').split('\n')) {
    const runs = [];
    const style = {italic: 0, bold: 0, underline: 0};
    const re = /<(\/?)([a-z0-9]+)[^>]*>|<[^>]*>/gi;
    let last = 0;
    let m;
    const push = t => {
      if (!t) return;
      runs.push({text: decodeEntities(t), italic: style.italic > 0, bold: style.bold > 0, underline: style.underline > 0});
    };
    while ((m = re.exec(raw))) {
      push(raw.slice(last, m.index));
      last = re.lastIndex;
      const key = {i: 'italic', b: 'bold', u: 'underline'}[(m[2] ?? '').toLowerCase()];
      if (key) style[key] = Math.max(0, style[key] + (m[1] ? -1 : 1));
    }
    push(raw.slice(last));
    if (runs.length) lines.push(runs);
  }
  return lines;
}

function blocksOf(text) {
  return text.replace(/^﻿/, '').replace(/\r\n?/g, '\n').split(/\n[ \t]*\n+/);
}

function cueFromBlock(block) {
  const lines = block.split('\n');
  const t = lines.findIndex(l => l.includes('-->'));
  if (t < 0 || t > 1) return null; // an optional id line, then the timing line
  const [a, b] = lines[t].split('-->');
  const start = parseTimestamp(a), end = parseTimestamp(b);
  if (!(end > start)) return null;
  const body = cueLines(lines.slice(t + 1).join('\n'));
  return body.length ? {start, end, lines: body} : null;
}

// WebVTT. Also returns its X-TIMESTAMP-MAP (HLS segments), if any: {mpegts, local}.
export function parseWebVTT(text) {
  const blocks = blocksOf(text);
  let timestampMap = null;
  const header = blocks[0] ?? '';
  const map = /X-TIMESTAMP-MAP=([^\n]*)/.exec(header);
  if (map) {
    const mpegts = /MPEGTS:(\d+)/.exec(map[1]);
    const local = /LOCAL:([0-9:.]+)/.exec(map[1]);
    timestampMap = {mpegts: mpegts ? Number(mpegts[1]) : 0, local: local ? parseTimestamp(local[1]) : 0};
  }
  const cues = [];
  for (const block of /^WEBVTT/.test(header) ? blocks.slice(1) : blocks) {
    if (/^(NOTE|STYLE|REGION)(\s|$)/.test(block)) continue;
    const cue = cueFromBlock(block);
    if (cue) cues.push(cue);
  }
  if (/^WEBVTT/.test(header) && header.includes('-->')) { // a cue right after the header line
    const cue = cueFromBlock(header.split('\n').slice(1).join('\n'));
    if (cue) cues.unshift(cue);
  }
  return {cues, timestampMap};
}

export function parseSRT(text) {
  const cues = [];
  for (const block of blocksOf(text)) {
    const cue = cueFromBlock(block.replace(/^\s*\d+\s*\n/, '')); // the cue number
    if (cue) cues.push(cue);
  }
  return {cues};
}

export function resolveUrl(base, ref) {
  if (/^[a-z][a-z0-9+.-]*:/i.test(ref)) return ref;
  const scheme = /^([a-z][a-z0-9+.-]*:)/i.exec(base)?.[1] ?? 'https:';
  if (ref.startsWith('//')) return scheme + ref;
  const origin = /^[a-z][a-z0-9+.-]*:\/\/[^/?#]*/i.exec(base)?.[0] ?? '';
  let path;
  if (ref.startsWith('/')) path = ref;
  else {
    const basePath = base.slice(origin.length).replace(/[?#].*$/, '');
    path = basePath.slice(0, basePath.lastIndexOf('/') + 1) + ref;
  }
  const [p, q = ''] = path.split(/(?=[?#])/);
  const out = [];
  for (const seg of p.split('/')) {
    if (seg === '..') { if (out.length > 1) out.pop(); } else if (seg !== '.') out.push(seg);
  }
  return origin + out.join('/') + q;
}

function attributes(line) {
  const attrs = {};
  const re = /([A-Z0-9-]+)=("([^"]*)"|[^,]*)/g;
  let m;
  while ((m = re.exec(line))) attrs[m[1]] = m[3] ?? m[2];
  return attrs;
}

// An HLS master playlist's subtitle renditions: [{title, language, uri, isDefault, forced}]
export function hlsSubtitleRenditions(text, baseUrl) {
  const out = [];
  for (const line of text.split(/\r?\n/)) {
    if (!line.startsWith('#EXT-X-MEDIA:')) continue;
    const a = attributes(line.slice(13));
    if (a.TYPE !== 'SUBTITLES' || !a.URI) continue;
    out.push({title: a.NAME ?? '', language: a.LANGUAGE ?? '', uri: resolveUrl(baseUrl, a.URI),
      isDefault: a.DEFAULT === 'YES', forced: a.FORCED === 'YES'});
  }
  return out;
}

// A media playlist's segments: [{start, duration, uri}] and whether it is complete (VOD).
export function hlsSegments(text, baseUrl) {
  const segments = [];
  let t = 0, duration = 0;
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trim();
    if (line.startsWith('#EXTINF:')) duration = parseFloat(line.slice(8)) || 0;
    else if (line && !line.startsWith('#')) {
      segments.push({start: t, duration, uri: resolveUrl(baseUrl, line)});
      t += duration;
      duration = 0;
    }
  }
  return {segments, ended: /#EXT-X-ENDLIST/.test(text)};
}

export function subtitleFormat(track) {
  const type = (track.type ?? '').toLowerCase();
  if (type.includes('subrip') || type === 'srt') return 'srt';
  if (type.includes('vtt')) return 'vtt';
  if (type.includes('mpegurl')) return 'hls';
  const path = (track.uri ?? '').replace(/[?#].*$/, '').toLowerCase();
  if (path.endsWith('.srt')) return 'srt';
  if (path.endsWith('.m3u8')) return 'hls';
  return 'vtt';
}

async function fetchText(uri) {
  const r = await fetch(uri);
  if (!r.ok) throw new Error(`${uri}: HTTP ${r.status}`);
  return r.text();
}

// Loads one subtitle track's cues. A file at once; an HLS rendition's playlist, then its segments
// as playback nears them (want(t) asks for those covering [t - 5 s, t + 60 s]). onCues gets the
// sorted cue list each time it grows.
export function createCueLoader(track, onCues, onError) {
  let cancelled = false;
  let cues = [];
  const publish = more => {
    if (cancelled || !more.length) return;
    const seen = new Set(cues.map(c => `${c.start}|${c.end}|${JSON.stringify(c.lines)}`));
    // segments repeat a cue that spans their boundary
    cues = cues.concat(more.filter(c => !seen.has(`${c.start}|${c.end}|${JSON.stringify(c.lines)}`)))
      .sort((a, b) => a.start - b.start);
    onCues(cues);
  };
  const fail = e => { if (!cancelled) onError?.(e); };
  const format = track.format ?? subtitleFormat(track);
  if (format !== 'hls') {
    fetchText(track.uri)
      .then(text => publish((format === 'srt' ? parseSRT(text) : parseWebVTT(text)).cues))
      .catch(fail);
    return {want() {}, cancel() { cancelled = true; }};
  }
  let segments = null;
  const requested = new Set();
  let firstMap = null; // cue times are shifted by how far a segment's timestamp map is from the first one's
  let lastWant = 0;
  const want = t => {
    lastWant = t;
    if (!segments) return;
    for (const s of segments) {
      if (s.start > t + 60 || s.start + s.duration < t - 5 || requested.has(s.uri)) continue;
      requested.add(s.uri);
      fetchText(s.uri).then(text => {
        const {cues: segCues, timestampMap} = parseWebVTT(text);
        let shift = 0;
        if (timestampMap) {
          if (!firstMap) firstMap = timestampMap;
          shift = (timestampMap.mpegts - firstMap.mpegts) / 90000 - (timestampMap.local - firstMap.local);
        }
        publish(shift ? segCues.map(c => ({...c, start: c.start + shift, end: c.end + shift})) : segCues);
      }).catch(e => { requested.delete(s.uri); fail(e); });
    }
  };
  fetchText(track.uri).then(text => {
    if (cancelled) return;
    segments = hlsSegments(text, track.uri).segments;
    want(lastWant);
  }).catch(fail);
  return {want, cancel() { cancelled = true; }};
}

// selectedTextTrack ({type, value}, as react-native-video takes it) -> track index, or -1.
// 'system' (the default) follows the TV's caption setting: on, a track in its caption language,
// else the stream's default one, else the first.
const ISO639_2 = {eng: 'en', deu: 'de', ger: 'de', fra: 'fr', fre: 'fr', spa: 'es', ita: 'it', por: 'pt',
  nld: 'nl', dut: 'nl', swe: 'sv', nor: 'no', dan: 'da', fin: 'fi', pol: 'pl', ces: 'cs', cze: 'cs',
  rus: 'ru', ukr: 'uk', tur: 'tr', ell: 'el', gre: 'el', heb: 'he', ara: 'ar', hin: 'hi', tha: 'th',
  vie: 'vi', ind: 'id', msa: 'ms', may: 'ms', zho: 'zh', chi: 'zh', jpn: 'ja', kor: 'ko', hun: 'hu', ron: 'ro'};
function sameLanguage(a, b) {
  const norm = l => {
    const p = String(l ?? '').toLowerCase().split(/[-_]/)[0];
    return ISO639_2[p] ?? p;
  };
  return norm(a) !== '' && norm(a) === norm(b);
}
export function textTrackIndex(tracks, selected, system) {
  if (!tracks.length) return -1;
  const {type = 'system', value} = selected ?? {};
  if (type === 'disabled') return -1;
  if (type === 'index') return tracks[value] ? Number(value) : -1;
  if (type === 'language') {
    const exact = tracks.findIndex(t => t.language.toLowerCase() === String(value).toLowerCase());
    return exact >= 0 ? exact : tracks.findIndex(t => sameLanguage(t.language, value));
  }
  if (type === 'title') return tracks.findIndex(t => t.title === value);
  if (!system?.enabled) return -1;
  const byLanguage = system.language ? tracks.findIndex(t => sameLanguage(t.language, system.language)) : -1;
  if (byLanguage >= 0) return byLanguage;
  const byDefault = tracks.findIndex(t => t.isDefault);
  return byDefault >= 0 ? byDefault : 0;
}

// The cues showing at t (seconds), and when that next changes (seconds; Infinity: never).
export function activeCues(cues, t) {
  const active = [];
  let next = Infinity;
  for (const c of cues) {
    if (c.start > t) { next = Math.min(next, c.start); break; } // sorted by start
    if (c.end > t) { active.push(c); next = Math.min(next, c.end); }
  }
  return {active, next};
}
