// The audio tracks of an HLS or DASH stream, and the stream with one of them only. The TV's player
// stalls when told to switch tracks of a stream (NDL_MediaSelectTrack), so Video.js loads a copy of
// the playlist that offers the chosen track alone.
import {attributes, resolveUrl} from './subtitles.js';

const tagAttributes = tag => {
  const out = {};
  for (const m of tag.matchAll(/([\w:.-]+)\s*=\s*(?:"([^"]*)"|'([^']*)')/g)) out[m[1]] = m[2] ?? m[3];
  return out;
};
const unique = tracks => {
  const seen = new Map();
  for (const t of tracks) if (!seen.has(t.key)) seen.set(t.key, t);
  return [...seen.values()].map((t, index) => ({index, ...t}));
};

// --- HLS: a master playlist's #EXT-X-MEDIA:TYPE=AUDIO renditions
const hlsAudio = line => {
  if (!line.startsWith('#EXT-X-MEDIA:')) return null;
  const a = attributes(line.slice(13));
  // the same track in several groups (one per codec or bit rate) is one track
  return a.TYPE !== 'AUDIO' ? null : {group: a['GROUP-ID'], track: {key: JSON.stringify([a.LANGUAGE ?? '', a.NAME ?? '']),
    language: a.LANGUAGE ?? '', title: a.NAME ?? '', codec: '', channels: parseInt(a.CHANNELS, 10) || 0}};
};

function hlsWithAudio(text, baseUrl, key) {
  const lines = text.split(/\r?\n/);
  const groups = new Set(lines.map(hlsAudio).filter(m => m?.track.key === key).map(m => m.group));
  const out = [];
  let dropNext = false; // the URI line of a dropped variant
  for (const line of lines) {
    const media = hlsAudio(line);
    if (media) {
      if (media.track.key !== key) continue;
      const rest = line.replace(/,?\b(DEFAULT|AUTOSELECT)=(YES|NO)/g, '');
      out.push(absolute(rest, baseUrl) + ',DEFAULT=YES,AUTOSELECT=YES');
    } else if (line.startsWith('#EXT-X-STREAM-INF:')) {
      const {AUDIO} = attributes(line.slice(18));
      dropNext = AUDIO != null && !groups.has(AUDIO);
      if (!dropNext) out.push(line);
    } else if (line.startsWith('#')) out.push(absolute(line, baseUrl));
    else if (line.trim()) {
      if (!dropNext) out.push(resolveUrl(baseUrl, line.trim()));
      dropNext = false;
    }
  }
  return out.join('\n') + '\n';
}
const absolute = (line, baseUrl) => line.replace(/\bURI="([^"]*)"/, (m, uri) => `URI="${resolveUrl(baseUrl, uri)}"`);

// --- DASH: the audio AdaptationSets of an on-demand MPD (a live one is fetched again by the player)
const ADAPTATION_SET = /<AdaptationSet\b[^>]*(?:\/>|>[\s\S]*?<\/AdaptationSet>)/g;
const unescapeXml = s => s.replace(/&(lt|gt|quot|apos|amp);/g, (m, n) => ({lt: '<', gt: '>', quot: '"', apos: "'", amp: '&'}[n]));
const escapeXml = s => s.replace(/&/g, '&amp;').replace(/</g, '&lt;');

const dashAudio = set => {
  const a = tagAttributes(/<AdaptationSet\b[^>]*>/.exec(set)[0]);
  const rep = tagAttributes(/<Representation\b[^>]*>/.exec(set)?.[0] ?? '');
  const type = a.contentType ?? (a.mimeType ?? rep.mimeType ?? '').split('/')[0];
  if (type !== 'audio') return null;
  const role = tagAttributes(/<Role\b[^>]*>/.exec(set)?.[0] ?? '').value ?? '';
  const label = /<Label\b[^>]*>([^<]*)<\/Label>/.exec(set)?.[1];
  const channels = tagAttributes(/<AudioChannelConfiguration\b[^>]*>/.exec(set)?.[0] ?? '').value;
  const language = a.lang ?? '', title = label ? unescapeXml(label) : role;
  return {key: JSON.stringify([language, title]), language, title, codec: a.codecs ?? rep.codecs ?? '', channels: Number(channels) || 0};
};

function dashWithAudio(text, baseUrl, key) {
  let out = text.replace(ADAPTATION_SET, set => {
    const t = dashAudio(set);
    return t && key != null && t.key !== key ? '' : set;
  });
  // relative URLs: from where the MPD is. Its own BaseURLs come before its first Period.
  const at = out.search(/<Period\b/);
  let head = out.slice(0, at);
  if (/<BaseURL\b/.test(head)) {
    head = head.replace(/(<BaseURL\b[^>]*>)([^<]*)/g, (m, tag, url) => tag + escapeXml(resolveUrl(baseUrl, unescapeXml(url.trim()))));
  } else {
    const base = `<BaseURL>${escapeXml(baseUrl.replace(/[?#].*$/, '').replace(/[^/]*$/, ''))}</BaseURL>`;
    const after = /<\/ProgramInformation>/.test(head) ? /<\/ProgramInformation>/ : /<MPD\b[^>]*>/;
    head = head.replace(after, m => m + base);
  }
  return head + out.slice(at);
}

/** A stream's audio tracks, if one can be chosen: [{index, key, language, title, codec, channels}] */
export function streamAudioTracks(text) {
  if (/^﻿?#EXTM3U/.test(text)) return unique(text.split(/\r?\n/).map(l => hlsAudio(l)?.track).filter(Boolean));
  if (!/<MPD\b/.test(text) || !/<Period\b/.test(text) || /<MPD\b[^>]*\btype\s*=\s*["']dynamic/.test(text)) return [];
  return unique((text.replace(/<!--[\s\S]*?-->/g, '').match(ADAPTATION_SET) ?? []).map(dashAudio).filter(Boolean));
}

/** The playlist at baseUrl with that one of its audio tracks only (null: all; DASH), and absolute URLs. */
export function streamWithAudio(text, baseUrl, track) {
  return /<MPD\b/.test(text) ? dashWithAudio(text.replace(/<!--[\s\S]*?-->/g, ''), baseUrl, track?.key) : hlsWithAudio(text, baseUrl, track.key);
}

// What the player of some TVs doesn't take in a DASH stream: VP9, VP8, Opus, Vorbis and WebM, and
// WebVTT in MP4 (webOS 6 has no GStreamer parser for it: the whole stream fails)
const tagsOf = set => set.match(/<(?:AdaptationSet|Representation)\b[^>]*>/g).map(tagAttributes);
const codecsOf = tags => tags.map(t => t.codecs).filter(Boolean);
const isWvtt = set => {
  const codecs = codecsOf(tagsOf(set));
  return codecs.length > 0 && codecs.every(c => /^wvtt/i.test(c));
};
const isWeb = set => {
  const tags = tagsOf(set);
  const codecs = codecsOf(tags);
  return tags.some(t => /webm/i.test(t.mimeType ?? '')) || (codecs.length > 0 && codecs.every(c => /^(vp0?[89]|opus|vorbis)/i.test(c)));
};
const dashKind = set => {
  const [a, rep = {}] = tagsOf(set);
  const type = a.contentType ?? (a.mimeType ?? rep.mimeType ?? '').split('/')[0];
  return `${type} ${type === 'audio' ? a.lang ?? '' : ''}`;
};

/**
 * An on-demand MPD without its WebVTT-in-MP4 subtitles, and without its VP9 and Opus versions where it
 * has the same in other codecs; null when that leaves nothing out. Some TVs (webOS 6) refuse a whole
 * stream that has them.
 */
export function streamWithoutUnsupported(text) {
  if (!/<MPD\b/.test(text) || /<MPD\b[^>]*\btype\s*=\s*["']dynamic/.test(text)) return null;
  const plain = text.replace(/<!--[\s\S]*?-->/g, '');
  const out = plain.replace(/<Period\b[\s\S]*?<\/Period>/g, period => {
    const kept = new Set((period.match(ADAPTATION_SET) ?? []).filter(s => !isWeb(s)).map(dashKind));
    return period.replace(ADAPTATION_SET, s => (isWvtt(s) || (isWeb(s) && kept.has(dashKind(s))) ? '' : s));
  });
  return out === plain ? null : out;
}
