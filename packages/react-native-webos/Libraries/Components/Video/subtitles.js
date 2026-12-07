// Subtitles for <Video>: WebVTT and SRT files, and the WebVTT subtitle renditions of an HLS stream.
// LG's media pipeline doesn't report an HLS stream's subtitles to apps (webOS 6.5: no subtitle
// tracks, no subtitle events), so they are fetched and parsed here and drawn as text by Video.js.
//
// A cue: {start, end, lines: [[{text, italic, bold, underline}, ...], ...]} (seconds, lines of runs),
// and `layout` when it is placed somewhere else than bottom centre (cueLayout).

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
  const text = lines.slice(t + 1).join('\n');
  const body = cueLines(text);
  if (!body.length) return null;
  const layout = cueLayout(b.replace(/^\s*[0-9:.,]+/, ''), text);
  return layout ? {start, end, lines: body, layout} : {start, end, lines: body};
}

// Where a cue goes: WebVTT cue settings (line, position, size, align) or an SRT/ASS {\anN} tag.
// null: the default, bottom centre. Otherwise {line, position, size, align}:
//   line: {percent: 0-100} (the box's top there), {index: n} (n >= 0 lines from the top, -1 the
//         last line), {middle: true} (centred), or null (the bottom)
//   position: 0-100 (where the box's anchor is, across), or null (from align)
//   size: 0-100 (the box's width), align: 'left' | 'center' | 'right' (text, and the anchor)
//   vertical: 'rl' | 'lr' (WebVTT vertical:): the lines are columns, from the right or the left;
//     then line is across (from that side), and position, size and align are down
export function cueLayout(settings, text = '') {
  const out = {line: null, position: null, size: 100, align: 'center'};
  let set = false;
  const an = /\{\\an([1-9])\}/.exec(text);
  if (an) {
    const n = Number(an[1]);
    out.line = n >= 7 ? {index: 0} : n >= 4 ? {middle: true} : null;
    out.align = ['left', 'center', 'right'][(n - 1) % 3];
    set = out.line !== null || out.align !== 'center';
  }
  for (const [, key, value] of (settings ?? '').matchAll(/(\w+):(\S+)/g)) {
    const pct = /^(-?[\d.]+)%/.exec(value);
    if (key === 'line') {
      const v = value.split(',')[0];
      if (v.endsWith('%')) out.line = {percent: clamp(parseFloat(v), 0, 100)};
      else if (v !== 'auto' && Number.isFinite(parseFloat(v))) out.line = {index: Math.trunc(parseFloat(v))};
      if (out.line?.index === -1) out.line = null;
    } else if (key === 'position' && pct) out.position = clamp(parseFloat(pct[1]), 0, 100);
    else if (key === 'size' && pct) out.size = clamp(parseFloat(pct[1]), 0, 100);
    else if (key === 'align') out.align = {start: 'left', left: 'left', end: 'right', right: 'right'}[value] ?? 'center';
    else if (key === 'vertical' && (value === 'rl' || value === 'lr')) out.vertical = value;
    else continue;
    set = true;
  }
  const isDefault = out.line === null && out.position === null && out.size === 100 && out.align === 'center' && !out.vertical;
  return set && !isDefault ? out : null;
}
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

// A placed cue's box in the subtitle area ({width, height}): {left, top, width, textAlign}. height:
// the box's (estimated) height, lineHeight: one line's; the box is kept inside the area.
export function cueBox(layout, area, height, lineHeight) {
  const width = (area.width * layout.size) / 100;
  const anchor = layout.position ?? (layout.align === 'left' ? 0 : layout.align === 'right' ? 100 : 50);
  let left = (area.width * anchor) / 100 - (layout.align === 'left' ? 0 : layout.align === 'right' ? width : width / 2);
  left = clamp(left, 0, Math.max(0, area.width - width));
  const {line} = layout;
  let top;
  if (!line) top = area.height - height;
  else if (line.middle) top = (area.height - height) / 2;
  else if (line.percent != null) top = (area.height * line.percent) / 100;
  else top = line.index >= 0 ? line.index * lineHeight : area.height + (line.index + 1) * lineHeight - height;
  return {left, top: clamp(top, 0, Math.max(0, area.height - height)), width, textAlign: layout.align};
}

// A vertical cue's box ({left, top, height, align}): width is its columns' (estimated), column one
// column's. Columns start from the right (rl) or left (lr) edge, or at line (a percentage: the
// box's near edge; an index: that many columns in); down: size, position and align as across.
export function verticalCueBox(layout, area, width, column) {
  const height = (area.height * layout.size) / 100;
  const anchor = layout.position ?? (layout.align === 'left' ? 0 : layout.align === 'right' ? 100 : 50);
  const top = (area.height * anchor) / 100 - (layout.align === 'left' ? 0 : layout.align === 'right' ? height : height / 2);
  const rl = layout.vertical === 'rl';
  const {line} = layout;
  let near; // distance of the box's near edge from its side
  if (!line || line.middle) near = line?.middle ? (area.width - width) / 2 : 0;
  else if (line.percent != null) near = (area.width * line.percent) / 100;
  else near = line.index >= 0 ? line.index * column : area.width + (line.index + 1) * column - width;
  near = clamp(near, 0, Math.max(0, area.width - width));
  return {left: rl ? area.width - near - width : near, top: clamp(top, 0, Math.max(0, area.height - height)), height,
    align: layout.align};
}

// A cue's lines (lists of styled runs) as vertical columns: each a list of one-character lines,
// so the characters stand upright one under another (CJK's way; Latin letters stack the same).
export function verticalColumns(lines) {
  return lines.map(runs => runs.flatMap(r => Array.from(r.text).map(ch => [{...r, text: ch}])));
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

export function attributes(line) {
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
// (and for a live one: each segment's media sequence number, the target duration in seconds)
export function hlsSegments(text, baseUrl) {
  const segments = [];
  let t = 0, duration = 0;
  let seq = Number(/#EXT-X-MEDIA-SEQUENCE:(\d+)/.exec(text)?.[1] ?? 0);
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trim();
    if (line.startsWith('#EXTINF:')) duration = parseFloat(line.slice(8)) || 0;
    else if (line && !line.startsWith('#')) {
      segments.push({start: t, duration, uri: resolveUrl(baseUrl, line), seq: seq++});
      t += duration;
      duration = 0;
    }
  }
  const targetDuration = Number(/#EXT-X-TARGETDURATION:([\d.]+)/.exec(text)?.[1]) || 6;
  return {segments, ended: /#EXT-X-ENDLIST/.test(text), targetDuration};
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
// as playback nears them (want(t) asks for those covering [t - 5 s, t + 60 s]). A live rendition's
// playlist (no #EXT-X-ENDLIST) is fetched again every target duration, and its new segments are
// placed after the ones known, by media sequence number. onCues gets the sorted cue list each
// time it grows. opts: {fetchText, setTimeout, clearTimeout} (tests).
export function createCueLoader(track, onCues, onError, opts = {}) {
  const get = opts.fetchText ?? fetchText;
  const later = opts.setTimeout ?? setTimeout, cancelLater = opts.clearTimeout ?? clearTimeout;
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
    get(track.uri)
      .then(text => publish((format === 'srt' ? parseSRT(text) : parseWebVTT(text)).cues))
      .catch(fail);
    return {want() {}, cancel() { cancelled = true; }};
  }
  const segments = new Map(); // media sequence -> {start, duration, uri}
  const requested = new Set();
  let firstMap = null; // cue times are shifted by how far a segment's timestamp map is from the first one's
  let lastWant = 0;
  let timer = null;
  const want = t => {
    lastWant = t;
    for (const s of segments.values()) {
      if (s.start > t + 60 || s.start + s.duration < t - 5 || requested.has(s.uri)) continue;
      requested.add(s.uri);
      get(s.uri).then(text => {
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
  // a playlist's segments, timed: the first from 0; a later (live) one continuing from a segment
  // already known, or after the last known when it skipped past them all
  const add = list => {
    let known = list.find(s => segments.has(s.seq));
    let base;
    if (!segments.size) base = 0;
    else if (known) base = segments.get(known.seq).start - known.start;
    else {
      const last = [...segments.values()].reduce((a, b) => (b.seq > a.seq ? b : a));
      const first = list[0];
      base = last.start + last.duration + (first ? (first.seq - last.seq - 1) * last.duration : 0) - (first?.start ?? 0);
    }
    for (const s of list)
      if (!segments.has(s.seq)) segments.set(s.seq, {...s, start: base + s.start});
  };
  const load = () => {
    timer = null;
    get(track.uri).then(text => {
      if (cancelled) return;
      const playlist = hlsSegments(text, track.uri);
      add(playlist.segments);
      want(lastWant);
      if (!playlist.ended) timer = later(load, playlist.targetDuration * 1000);
    }).catch(e => {
      fail(e);
      if (!cancelled && segments.size) timer = later(load, 10000); // a live playlist: try again
    });
  };
  load();
  return {want, cancel() { cancelled = true; if (timer) cancelLater(timer); }};
}

// The TV's caption style (Settings > Accessibility > Closed captions, category 'caption') as a
// subtitleStyle, when the user chose a manual style ({} for 'auto'): size, text and background
// colour and opacity, the text's edge ({type, color}; drawn by captionEdge()) and font.
export const CAPTION_KEYS = ['captionStyle', 'captionSize', 'captionTextColor', 'captionTextOpacity', 'captionBgColor',
  'captionBgOpacity', 'captionEdgeType', 'captionEdgeColor', 'captionFont'];
// captionFont font1..font7 (CEA-708's fonts; font0 is the default): the families Android's
// caption styles name, which the runtime draws with the TV's own caption fonts
const CAPTION_FONTS = {font1: 'serif-monospace', font2: 'serif', font3: 'monospace', font4: 'sans-serif',
  font5: 'casual', font6: 'cursive', font7: 'sans-serif-smallcaps'};
const CAPTION_COLORS = {white: [255, 255, 255], black: [0, 0, 0], red: [255, 0, 0], green: [0, 255, 0], blue: [0, 0, 255],
  cyan: [0, 255, 255], magenta: [255, 0, 255], yellow: [255, 255, 0]};
const CAPTION_OPACITY = {solid: 1, flash: 1, translucent: 0.5, transparent: 0};
const CAPTION_EDGES = ['uniform', 'raised', 'depressed', 'left_drop_shadow', 'right_drop_shadow'];

export function captionStyle(settings) {
  if (settings?.captionStyle !== 'manual') return {};
  const rgba = (color, opacity, fallback) => {
    const c = CAPTION_COLORS[color] ?? fallback;
    return `rgba(${c.join(',')},${CAPTION_OPACITY[opacity] ?? 1})`;
  };
  const style = {
    fontScale: {small: 0.8, standard: 1, large: 1.3}[settings.captionSize] ?? 1,
    color: rgba(settings.captionTextColor, settings.captionTextOpacity, CAPTION_COLORS.white),
    backgroundColor: rgba(settings.captionBgColor, settings.captionBgOpacity, CAPTION_COLORS.black),
  };
  if (CAPTION_FONTS[settings.captionFont]) style.fontFamily = CAPTION_FONTS[settings.captionFont];
  if (CAPTION_EDGES.includes(settings.captionEdgeType)) {
    // the edge is as opaque as the text
    style.edge = {type: settings.captionEdgeType, color: rgba(settings.captionEdgeColor, settings.captionTextOpacity, CAPTION_COLORS.black)};
  }
  return style;
}

// A caption edge ({type, color}) at a font size, drawn as Android's caption renderer draws it:
//   shadows: text shadows ({dx, dy, radius, color}) the text casts (raised / depressed: a light
//     one up-left and a dark one down-right, or the other way; drop shadows: one, to the side)
//   copies: offsets ({dx, dy}) at which the text is drawn again, in the edge colour, under the
//     text (uniform: an outline, the text drawn around itself)
export function captionEdge(edge, fontSize) {
  if (!edge) return {shadows: [], copies: []};
  const {type, color} = edge;
  if (type === 'uniform') {
    const w = Math.max(1, Math.round(fontSize / 20));
    const copies = [];
    for (const dy of [-w, 0, w]) for (const dx of [-w, 0, w]) if (dx || dy) copies.push({dx, dy});
    return {shadows: [], copies, color};
  }
  if (type === 'left_drop_shadow' || type === 'right_drop_shadow') {
    const d = Math.max(2, Math.round(fontSize / 15));
    return {shadows: [{dx: type === 'left_drop_shadow' ? -d : d, dy: d, radius: d, color}], copies: []};
  }
  if (type === 'raised' || type === 'depressed') {
    const o = Math.max(1, Math.round(fontSize / 25));
    const light = 'rgba(255,255,255,1)';
    const [up, down] = type === 'raised' ? [light, color] : [color, light];
    return {shadows: [{dx: -o, dy: -o, radius: o * 2, color: up}, {dx: o, dy: o, radius: o * 2, color: down}], copies: []};
  }
  return {shadows: [], copies: []};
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
