// <Video> for webOS, played the way LG's flutter-webos video_player plugin plays it: through LG's
// NDL media library (native WebOSMediaPlayer module) into an exported video window that the
// runtime keeps positioned over this view, with the UI cleared to transparent above it.
//
//   <Video source={{uri}} style={{width: 960, height: 540}} paused={false} repeat
//          onLoad={({duration, naturalSize}) => ...} onProgress={({currentTime, playableDuration}) => ...}
//          onEnd={...} onError={e => ...} onBuffer={({isBuffering}) => ...} ref={ref}
//          onSeek={({currentTime, seekTime}) => ...}
//          resizeMode="contain" | "cover" | "stretch" volume={0..1} muted rate={1}
//          selectedAudioTrack={{type: 'index' | 'language' | 'title', value}}
//          loadTimeout={30000}
//          textTracks={[{title, language, type: 'text/vtt' | 'application/x-subrip', uri}]}
//          selectedTextTrack={{type: 'system' | 'disabled' | 'index' | 'language' | 'title', value}}
//          onTextTracks={({textTracks}) => ...} onTextTrackDataChanged={({subtitleTracks}) => ...}
//          subtitleStyle={{fontSize, fontFamily, paddingTop, paddingBottom, paddingLeft, paddingRight, opacity,
//                          subtitlesFollowVideo, color, backgroundColor, fontWeight, edge: {type, color},
//                          textShadowColor, textShadowOffset, textShadowRadius}} />
//   (the TV's own caption style, when the user set one, applies under subtitleStyle)
//   ref.current.seek(seconds)
//
// source.startPosition (ms): where playback starts. source.headers: sent with the media's requests.
// Protected video: source.drm (or the drm prop): {type: 'playready' | 'widevine', licenseServer, headers,
// customData} (Libraries/Components/Video/drm.js).
//
// Subtitles: sidecar WebVTT/SRT files (textTracks), and an HLS stream's WebVTT subtitle renditions
// (listed after the sidecar tracks). The TV's player shows none: they are drawn by the app as
// text, at the bottom of the picture unless a cue is placed elsewhere. selectedTextTrack 'system'
// (the default) follows the TV's caption setting (Settings > Accessibility > Closed captions) and
// its caption language.
// WebVTT cue settings (line, position, size, align) and SRT {\anN} place cues; <i>, <b>, <u> are
// kept. A live stream's subtitle playlist is fetched again as it grows.
//
// onLoad also lists the media's audio tracks: audioTracks [{index, language, title, codec, channels}].
// selectedAudioTrack switches tracks of progressive media (MP4, ...), HLS and on-demand DASH streams. A
// stream is loaded again with that track (audioStreams.js), at the same position: a short gap.
// loadTimeout (ms, 0 = none): if the media server neither loads the source nor reports an error in
// that time, the player is unloaded and onError gets {error: {errorCode: 'timeout', errorText}}.
//
// Volume, mute and rate go to LG's media server (com.webos.media setVolume, setAudioMute / setPlayRate) by the
// player's mediaId. Before webOS 5 NDL has one global player (one <Video> at a time) and cannot
// crop, so cover shows the whole picture there.
//
// The app's appinfo.json needs "transparent": true (the video plane is under the UI surface).
import React, {forwardRef, useEffect, useImperativeHandle, useMemo, useRef, useState} from 'react';
import {AppState, DeviceEventEmitter, Platform, Text, TurboModuleRegistry, View} from 'react-native';
import {Luna} from './luna';
import {forgetMediaAudio, setMediaAudio} from './mediaAudio';
import {acquireSlot, releaseSlot} from './mediaSlots';
import {activateKeepAwake, deactivateKeepAwake} from './keepAwake';
import {activeCues, CAPTION_KEYS, captionEdge, captionStyle, createCueLoader, cueBox, hlsSubtitleRenditions, subtitleFormat, textTrackIndex, verticalColumns, verticalCueBox} from './Libraries/Components/Video/subtitles';
import {prepareDrm} from './Libraries/Components/Video/drm';
import {streamAudioTracks, streamWithAudio, streamWithoutUnsupported} from './Libraries/Components/Video/audioStreams';
import VideoSurface from './Libraries/Components/Video/WebOSVideoSurfaceNativeComponent.webos.js';

const Media = TurboModuleRegistry.get('WebOSMediaPlayer');

function audioTracksOf(program) {
  return (Array.isArray(program.audioTrackInfo) ? program.audioTrackInfo : []).map((t, index) => ({
    index, language: t.language ?? '', title: t.role ?? '', codec: t.codec ?? '', channels: t.channels ?? 0,
  }));
}

// selectedAudioTrack ({type, value}, as react-native-video takes it) -> track index, or -1
function audioTrackIndex(tracks, selected) {
  if (!selected || !tracks.length) return -1;
  const {type, value} = selected;
  if (type === 'index') return tracks[value] ? value : -1;
  if (type === 'language') { // as the TV reports it ("de", "pt-BR"); "pt" also matches "pt-BR"
    const want = String(value).toLowerCase();
    const exact = tracks.findIndex(t => t.language.toLowerCase() === want);
    return exact >= 0 ? exact : tracks.findIndex(t => t.language.toLowerCase().split('-')[0] === want);
  }
  if (type === 'title') return tracks.findIndex(t => t.title === value);
  return -1;
}

// as the plugin does: a transport type only for streaming formats
function transportType(uri) {
  if (/^udp:\/\//.test(uri)) return 'UDP';
  if (/^rtp:\/\//.test(uri)) return 'RTP';
  if (/^rtsp:\/\//.test(uri)) return 'RTSP';
  if (/\.mpd(\?|$)|format=mpd/i.test(uri)) return 'MPEG-DASH';
  if (/m3u8/i.test(uri)) return 'HLS';
  if (/\.isml?\/manifest(\?|$)/i.test(uri)) return 'MSIIS'; // Smooth Streaming
  return null;
}

const NO_TRACKS = [];
const isStream = uri => ['HLS', 'MPEG-DASH'].includes(transportType(uri ?? ''));

// A stream's playlist: {uri, url (after redirects), text, tracks (audio)}; text '' if it can't be had
const PLAYLIST_TIMEOUT = 10000;
function fetchPlaylist(uri) {
  let timer;
  return Promise.race([
    fetch(uri).then(async r => {
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      const text = await r.text();
      return {uri, url: r.url || uri, text, tracks: streamAudioTracks(text)};
    }),
    new Promise((resolve, reject) => { timer = setTimeout(() => reject(new Error('timed out')), PLAYLIST_TIMEOUT); }),
  ]).catch(error => ({uri, url: uri, text: '', tracks: NO_TRACKS, error})).finally(() => clearTimeout(timer));
}
let nextVideoId = 0;

// The TV's caption setting, read once: {enabled, language (ISO 639-2, e.g. "eng"), style (its
// manual caption style as a subtitleStyle, under the app's own)}
let systemCaptions = null;
function readSystemCaptions() {
  systemCaptions ??= Luna.call('luna://com.webos.settingsservice/getSystemSettings',
    {category: 'caption', keys: ['captionEnable', 'digitalPlusCaptionLanguage', ...CAPTION_KEYS]})
    .then(r => ({enabled: r.settings?.captionEnable === 'on', language: r.settings?.digitalPlusCaptionLanguage ?? '',
      style: captionStyle(r.settings)}))
    .catch(() => ({enabled: false, language: '', style: {}})); // older TVs: no such category
  return systemCaptions;
}

// Where the picture is inside the view (resizeMode contain letterboxes it)
function pictureRect(view, source, resizeMode) {
  if (resizeMode !== 'contain' || !source.width || !source.height || !view.width || !view.height) {
    return {x: 0, y: 0, width: view.width, height: view.height};
  }
  const s = Math.min(view.width / source.width, view.height / source.height);
  const width = source.width * s, height = source.height * s;
  return {x: (view.width - width) / 2, y: (view.height - height) / 2, width, height};
}

// Cue text: lines of styled runs, with the caption style's edge (captionEdge) or the app's text
// shadow. Copies of the text sit under it in the same box (so they wrap the same way): the
// outline's, offset, and one per text shadow after the first (a text has one).
function CueText({lines, style, fontSize, textAlign = 'center', lineHeight = Math.round(fontSize * 1.3)}) {
  const color = style.color ?? '#fff';
  const text = {color, fontSize, lineHeight, textAlign, fontFamily: style.fontFamily};
  const content = lines.map((runs, i) => (
    <Text key={i}>
      {i > 0 ? '\n' : ''}
      {runs.map((r, j) => (
        <Text key={j} style={{fontStyle: r.italic ? 'italic' : 'normal', fontWeight: r.bold ? 'bold' : style.fontWeight ?? 'normal',
          textDecorationLine: r.underline ? 'underline' : 'none'}}>{r.text}</Text>
      ))}
    </Text>
  ));
  const appShadow = style.textShadowColor != null || style.textShadowOffset != null || style.textShadowRadius != null;
  const edge = appShadow ? {shadows: [], copies: []} : captionEdge(style.edge, fontSize);
  const shadow = s => s && {textShadowColor: s.color, textShadowOffset: {width: s.dx, height: s.dy}, textShadowRadius: s.radius};
  const own = appShadow
    ? {textShadowColor: style.textShadowColor, textShadowOffset: style.textShadowOffset, textShadowRadius: style.textShadowRadius}
    : shadow(edge.shadows[0]);
  const under = [
    ...edge.copies.map(c => ({color: edge.color, transform: [{translateX: c.dx}, {translateY: c.dy}]})),
    ...edge.shadows.slice(1).map(s => ({color, ...shadow(s)})),
  ];
  if (!under.length) return <Text style={[text, own]}>{content}</Text>;
  return (
    <View>
      {under.map((u, i) => (
        <Text key={i} style={[text, {position: 'absolute', left: 0, top: 0, right: 0}, u]}>{content}</Text>
      ))}
      <Text style={[text, own]}>{content}</Text>
    </View>
  );
}

function Subtitles({cues, view, picture, style = {}}) {
  if (!cues.length || !view.width) return null;
  const follow = style.subtitlesFollowVideo !== false;
  const area = follow ? picture : {x: 0, y: 0, width: view.width, height: view.height};
  const fontSize = style.fontSize ?? Math.max(20, Math.round(area.height * 0.05 * (style.fontScale ?? 1)));
  const lineHeight = Math.round(fontSize * 1.3);
  const box = {backgroundColor: style.backgroundColor ?? 'rgba(0,0,0,0.75)', borderRadius: fontSize * 0.15,
    paddingHorizontal: fontSize * 0.4, paddingVertical: fontSize * 0.1};
  const bottom = cues.filter(c => !c.layout).flatMap(c => c.lines);
  // placed cues (WebVTT line/position/size/align, {\anN}): inside the area less its padding
  const inner = {x: area.x + (style.paddingLeft ?? 0), y: area.y + (style.paddingTop ?? 0)};
  inner.width = area.width - (style.paddingLeft ?? 0) - (style.paddingRight ?? 0);
  inner.height = area.height - (style.paddingTop ?? 0) - (style.paddingBottom ?? Math.round(area.height * 0.06));
  return (
    <View pointerEvents="none" focusable={false} style={{position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, opacity: style.opacity ?? 1}}>
      {bottom.length > 0 && (
        <View style={{
          position: 'absolute', left: area.x + (style.paddingLeft ?? 0), width: area.width - (style.paddingLeft ?? 0) - (style.paddingRight ?? 0),
          bottom: view.height - area.y - area.height + (style.paddingBottom ?? Math.round(area.height * 0.06)),
          alignItems: 'center',
        }}>
          <View style={[box, {marginTop: style.paddingTop ?? 0}]}>
            <CueText lines={bottom} style={style} fontSize={fontSize} />
          </View>
        </View>
      )}
      {cues.filter(c => c.layout?.vertical).map((c, i) => {
        // vertical cues: columns of upright characters, from the right (rl) or the left (lr)
        const columns = verticalColumns(c.lines);
        const step = Math.round(fontSize * 1.15), column = Math.round(fontSize * 1.4);
        const width = columns.length * column + box.paddingVertical * 2;
        const b = verticalCueBox(c.layout, inner, width, column);
        const justify = b.align === 'left' ? 'flex-start' : b.align === 'right' ? 'flex-end' : 'center';
        return (
          <View key={`v${i}`} style={{position: 'absolute', left: inner.x + b.left, top: inner.y + b.top, height: b.height, justifyContent: justify}}>
            <View style={[box, {flexDirection: c.layout.vertical === 'rl' ? 'row-reverse' : 'row', alignItems: 'flex-start',
              paddingHorizontal: box.paddingVertical, paddingVertical: fontSize * 0.3}]}>
              {columns.map((col, j) => (
                <View key={j} style={{width: column, alignItems: 'center'}}>
                  <CueText lines={col} style={style} fontSize={fontSize} lineHeight={step} />
                </View>
              ))}
            </View>
          </View>
        );
      })}
      {cues.filter(c => c.layout && !c.layout.vertical).map((c, i) => {
        const height = c.lines.length * lineHeight + box.paddingVertical * 2;
        const b = cueBox(c.layout, inner, height, lineHeight);
        const items = b.textAlign === 'left' ? 'flex-start' : b.textAlign === 'right' ? 'flex-end' : 'center';
        return (
          <View key={i} style={{position: 'absolute', left: inner.x + b.left, top: inner.y + b.top, width: b.width, alignItems: items}}>
            <View style={box}><CueText lines={c.lines} style={style} fontSize={fontSize} textAlign={b.textAlign} /></View>
          </View>
        );
      })}
    </View>
  );
}

const Video = forwardRef(function Video(props, ref) {
  const {source, paused = false, repeat = false, resizeMode = 'contain', volume = 1, muted = false, rate = 1,
    selectedAudioTrack, drm: drmProp, loadTimeout = 30000, onLoad, onProgress, onEnd, onError, onBuffer, onSeek, onMediaEvent,
    textTracks, selectedTextTrack, onTextTracks, onTextTrackDataChanged, subtitleStyle, onLayout, children,
    ...rest} = props;
  const [mediaId, setMediaId] = useState(null); // the media server's id, once the player has loaded
  // With headers, the media comes through the runtime's proxy, which sends them (HttpsBridge): the
  // TV's player can't. Everything below, the playlist's fetch included, uses the proxy's URL.
  const headers = Object.entries(source?.headers ?? {}).filter(([, v]) => v != null).map(([k, v]) => `${k}: ${v}`);
  const headersKey = headers.join('\n');
  const proxyUri = useMemo(() => (headers.length && /^https?:/i.test(source?.uri ?? '')
    ? Media?.proxyUrl?.(source.uri, headers) || '' : null), [source?.uri, headersKey]); // eslint-disable-line react-hooks/exhaustive-deps
  const uri = proxyUri ?? source?.uri;
  useEffect(() => {
    if (proxyUri === '') latest.current.onError?.({error: {errorText: 'source.headers could not be used'}});
  }, [proxyUri]);
  const drm = source?.drm?.type ? source.drm : drmProp?.type ? drmProp : null;
  const drmRef = useRef(drm);
  drmRef.current = drm;
  const drmKey = drm ? JSON.stringify([drm.type, drm.licenseServer, drm.headers, drm.customData]) : '';
  const [windowId, setWindowId] = useState(null);
  const [sourceSize, setSourceSize] = useState({width: 0, height: 0}); // the window is placed once known
  const [mediaSlot, setMediaSlot] = useState(-1);
  const [audioTracks, setAudioTracks] = useState([]);
  const player = useRef({slot: -1, loaded: false, duration: 0});
  const latest = useRef(props);
  latest.current = props;
  // In the background (another app or Home on screen) the TV doesn't show the video: it pauses,
  // and plays on when the app is back (unless `paused` was set meanwhile).
  const [active, setActive] = useState(AppState.currentState !== 'background');
  const activeRef = useRef(active);
  activeRef.current = active;
  useEffect(() => {
    const sub = AppState.addEventListener('change', state => setActive(state !== 'background'));
    return () => sub.remove();
  }, []);
  // the screensaver is held off while the video plays (not while paused, ended or failed)
  const [playing, setPlaying] = useState(false);
  const keepAwakeTag = useRef(null);
  keepAwakeTag.current ??= `rnwebos-video-${++nextVideoId}`;
  useEffect(() => {
    if (!playing || paused || !active) return undefined;
    const tag = keepAwakeTag.current;
    activateKeepAwake(tag);
    return () => deactivateKeepAwake(tag);
  }, [playing, paused, active]);

  useImperativeHandle(ref, () => ({
    seek: seconds => {
      if (player.current.slot < 0) return;
      if (player.current.resumeAt != null && !player.current.loaded) { // loading again: from there instead
        player.current.resumeAt = seconds;
        return;
      }
      player.current.resumeAt = null;
      player.current.seekTarget = seconds;
      setClock(seconds);
      Media?.seek(player.current.slot, Math.round(seconds * 1000));
    },
    play: () => Media?.play(player.current.slot),
    pause: () => Media?.pause(player.current.slot),
  }), []);

  // A stream's playlist, for its audio tracks and subtitle renditions
  const [fetched, setPlaylist] = useState(null);
  const playlist = fetched?.uri === uri ? fetched : null;
  const playlistRequest = useRef(null);
  useEffect(() => {
    playlistRequest.current = null;
    if (!isStream(uri)) return undefined;
    let cancelled = false;
    playlistRequest.current = fetchPlaylist(uri).then(p => {
      if (cancelled) return p;
      if (p.error) latest.current.onMediaEvent?.({warning: {errorText: `playlist: ${p.error.message}`}});
      setPlaylist(p);
      return p;
    });
    return () => { cancelled = true; };
  }, [uri]);
  // What the player loads: the source, or for a stream's chosen audio track a copy of its playlist
  // with that track alone (null until the playlist is there, if nothing plays yet)
  const wantsTrack = isStream(uri) && selectedAudioTrack?.value != null;
  const streamIndex = wantsTrack && playlist ? audioTrackIndex(playlist.tracks, selectedAudioTrack) : -1;
  // a DASH stream the player refused as it is: loaded again, once, without what it may not
  // take (VP9, Opus, WebVTT in MP4)
  const [refused, setRefused] = useState(null); // its uri
  const trackUri = useMemo(() => {
    const text = playlist && refused === uri ? streamWithoutUnsupported(playlist.text) : null;
    const track = streamIndex >= 0 && playlist.tracks.length > 1 ? playlist.tracks[streamIndex] : null;
    if (!track && !text) return null;
    return Media?.serveText?.(streamWithAudio(text ?? playlist.text, playlist.url, track), /<MPD\b/.test(playlist.text) ? 'mpd' : 'm3u8') || null;
  }, [playlist, streamIndex, refused, uri]);
  const refusedRef = useRef(null);
  refusedRef.current = refused;
  const refusedId = useRef(null); // that load's media id: its errors come several at a time
  const lastPlay = useRef({});
  const playUri = wantsTrack && !playlist ? (lastPlay.current.uri === uri ? lastPlay.current.playUri : null) : trackUri ?? uri;
  lastPlay.current = {uri, playUri};
  const resume = useRef(null); // where playback was, when the same source is loaded with another audio track

  useEffect(() => {
    if (windowId == null || !playUri) return undefined;
    if (!Media) {
      latest.current.onError?.({error: {errorText: 'video playback is not available'}});
      return undefined;
    }
    const slot = acquireSlot(windowId);
    if (slot < 0) {
      latest.current.onError?.({error: {errorText: 'no media player available (NDL)'}});
      return undefined;
    }
    let settled = false; // its media has loaded, failed or been unloaded
    const from = resume.current?.uri === uri && resume.current.playUri !== playUri ? resume.current : null;
    resume.current = null;
    const startMs = Number(latest.current.source?.startPosition);
    const startAt = (from ? from.time : startMs > 0 && Number.isFinite(startMs) ? startMs / 1000 : 0) || null;
    player.current = {slot, loaded: false, duration: 0, currentTime: startAt ?? 0, seekTarget: null, resumeAt: startAt,
      reported: from?.reported ?? false};
    setMediaSlot(slot);
    let timer = null;
    let resumeTimer = null;
    let cancelled = false;
    const settle = () => { if (timer) { clearTimeout(timer); timer = null; } };
    const timeout = latest.current.loadTimeout ?? 30000;
    if (timeout > 0) {
      timer = setTimeout(() => {
        timer = null;
        if (player.current.loaded) return;
        player.current.timedOut = true; // a late load is ignored
        settled = Media.unload(slot) || settled;
        latest.current.onError?.({error: {errorCode: 'timeout', errorText: `media did not load in ${timeout / 1000} s`}});
      }, timeout);
    }
    const sub = DeviceEventEmitter.addListener('webosMediaEvent', ({slot: s, event, at}) => {
      if (s !== slot || typeof event !== 'object' || event == null) return;
      const id = Object.values(event)[0]?.mediaId ?? event.mediaId;
      if (event.error && id && id === refusedId.current) return;
      if (event.loadCompleted || event.error) settled = true;
      if (player.current.timedOut) return;
      const p = latest.current;
      p.onMediaEvent?.(event);
      if (event.loadCompleted) {
        settle();
        if (id) setMediaId(id);
        player.current.loaded = true;
        setPlaying(true);
        if (player.current.resumeAt != null) {
          const ok = Media.seek(slot, Math.round(player.current.resumeAt * 1000));
          if (!ok) player.current.resumeAt = null;
          else resumeTimer = setTimeout(() => { player.current.resumeAt = null; }, 10000); // its seekDone may not come
        }
        if (!p.paused && activeRef.current) Media.play(slot);
      } else if (event.sourceInfo) {
        const program = event.sourceInfo.programInfo?.[0] ?? {};
        const v = program.videoTrackInfo?.[0] ?? {};
        player.current.duration = (program.duration ?? 0) / 1000;
        if (v.width && v.height) setSourceSize({width: v.width, height: v.height});
        const tracks = audioTracksOf(program);
        setAudioTracks(tracks);
        if (player.current.reported) return; // the same source, with another audio track
        player.current.reported = true;
        const load = audio => latest.current.onLoad?.({duration: player.current.duration,
          naturalSize: {width: v.width ?? 0, height: v.height ?? 0}, audioTracks: audio});
        // a stream's tracks as its playlist lists them: those selectedAudioTrack chooses from
        if (!playlistRequest.current) load(tracks);
        else playlistRequest.current.then(list => {
          if (!cancelled) load(list.tracks.length ? list.tracks.map(({key, ...t}) => t) : tracks);
        });
      } else if (event.videoInfo?.width && event.videoInfo?.height) {
        setSourceSize({width: event.videoInfo.width, height: event.videoInfo.height});
      } else if (event.currentTime) {
        if (player.current.resumeAt != null) return; // not back where it was yet
        player.current.currentTime = (event.currentTime.currentTime ?? 0) / 1000;
        setClock(player.current.currentTime, at);
        p.onProgress?.({currentTime: player.current.currentTime, duration: player.current.duration,
          playableDuration: Math.max(player.current.currentTime, player.current.playable ?? 0), seekableDuration: player.current.duration});
      } else if (event.bufferRange) { // what is loaded, in whole seconds
        player.current.playable = event.bufferRange.endTime ?? 0;
      } else if (event.seekDone) {
        const target = player.current.seekTarget;
        player.current.seekTarget = null;
        if (player.current.resumeAt != null) { // our own seek
          setClock(player.current.resumeAt);
          player.current.resumeAt = null;
          return;
        }
        p.onSeek?.({currentTime: target ?? player.current.currentTime, seekTime: target ?? player.current.currentTime});
      } else if (event.bufferingStart) {
        player.current.buffering = true;
        setClock(player.current.currentTime);
        p.onBuffer?.({isBuffering: true});
      } else if (event.bufferingEnd) {
        player.current.buffering = false;
        setClock(player.current.currentTime);
        p.onBuffer?.({isBuffering: false});
      } else if (event.endOfStream) {
        if (p.repeat) {
          Media.seek(slot, 0);
          Media.play(slot);
        } else {
          setPlaying(false);
          p.onEnd?.();
        }
      } else if (event.error) {
        settle();
        setPlaying(false);
        const failed = () => latest.current.onError?.({error: event.error});
        // 104 "Failed To Load", 100 "Playing error" (also after it has loaded)
        if (![100, 104].includes(event.error.errorCode) || refusedRef.current === uri ||
            transportType(uri) !== 'MPEG-DASH' || !playlistRequest.current) return failed();
        playlistRequest.current.then(list => {
          if (cancelled) return;
          if (streamWithoutUnsupported(list.text)) {
            refusedId.current = id;
            setRefused(uri);
          } else failed();
        });
      }
    });
    const transport = transportType(uri);
    const payload = {
      ...(transport ? {mediaTransportType: transport} : {}),
      option: {appId: Platform.constants.appId, ...(windowId ? {windowId} : {})},
    };
    const load = () => {
      if (Media.load(slot, playUri, JSON.stringify(payload))) return;
      settled = true;
      settle();
      latest.current.onError?.({error: {errorText: 'load failed'}});
    };
    let stopDrm = null;
    if (!drmRef.current) load();
    else {
      settled = true; // nothing is loading yet
      const failed = e => {
        if (cancelled || player.current.timedOut) return;
        settle();
        setPlaying(false);
        latest.current.onError?.({error: {errorCode: 'drm', errorText: e.message}});
      };
      prepareDrm(drmRef.current, failed).then(({option, stop}) => {
        if (cancelled || player.current.timedOut) return stop();
        stopDrm = stop;
        payload.option.drm = option;
        settled = false;
        return load();
      }).catch(failed);
    }
    return () => {
      settle();
      cancelled = true;
      clearTimeout(resumeTimer);
      const {loaded, duration, seekTarget, resumeAt, reported} = player.current;
      // (a live stream has no duration: it goes on live)
      resume.current = {uri, playUri, reported, time: resumeAt ?? (loaded && duration > 0 ? seekTarget ?? position() : 0)};
      sub.remove();
      releaseSlot(slot, windowId, settled);
      stopDrm?.();
      player.current = {slot: -1, loaded: false, duration: 0};
      setMediaSlot(-1);
      setMediaId(null);
      setPlaying(false);
      setAudioTracks([]);
    };
  }, [windowId, playUri, drmKey]); // eslint-disable-line react-hooks/exhaustive-deps

  useEffect(() => {
    if (player.current.loaded) (paused || !active ? Media.pause : Media.play)(player.current.slot);
    setClock(player.current.currentTime ?? 0);
  }, [paused, active]);

  // --- subtitles ---
  // The playback position between the player's reports (every 0.2 s of media time): the last one,
  // advanced at the play rate while playing, from when the runtime received it (`at`, ms since the
  // epoch): a busy JS thread gets reports up to ~0.4 s late (C1, hello app).
  const clock = useRef({time: 0, at: 0});
  const subtitleTick = useRef(null);
  function setClock(time, at = Date.now()) {
    clock.current = {time, at};
    subtitleTick.current?.();
  }
  const position = () => {
    const p = latest.current, c = clock.current;
    const running = player.current.loaded && player.current.resumeAt == null && !p.paused && !player.current.buffering;
    return c.time + (running ? (Date.now() - c.at) / 1000 * (p.rate ?? 1) : 0);
  };
  // an HLS stream's subtitle renditions, from its master playlist
  const hlsTracks = useMemo(() => (playlist && transportType(uri) === 'HLS'
    ? hlsSubtitleRenditions(playlist.text, playlist.url).map(t => ({...t, type: 'application/x-mpegURL', format: 'hls'}))
    : NO_TRACKS), [playlist, uri]);
  const [system, setSystem] = useState(null);
  // (its track choice for selectedTextTrack 'system', its caption style for every track)
  useEffect(() => { readSystemCaptions().then(setSystem); }, []);
  const sidecarKey = JSON.stringify(textTracks ?? []);
  const tracks = useMemo(() => [
    ...(textTracks ?? []).filter(t => t?.uri).map(t => ({title: t.title ?? '', language: t.language ?? '',
      type: t.type ?? '', uri: t.uri, format: subtitleFormat(t), isDefault: false})),
    ...hlsTracks,
  ], [sidecarKey, hlsTracks]); // eslint-disable-line react-hooks/exhaustive-deps
  const textIndex = textTrackIndex(tracks, selectedTextTrack, system);
  useEffect(() => {
    if (!tracks.length) return;
    latest.current.onTextTracks?.({textTracks: tracks.map((t, index) => ({index, title: t.title, language: t.language,
      type: t.type, selected: index === textIndex}))});
  }, [tracks, textIndex]);
  const [cues, setCues] = useState([]);
  const [shown, setShown] = useState([]);
  const track = tracks[textIndex];
  useEffect(() => {
    setCues([]);
    if (!track) return undefined;
    const loader = createCueLoader(track, setCues,
      e => latest.current.onMediaEvent?.({warning: {errorText: `subtitles: ${e.message}`}}));
    player.current.cueLoader = loader;
    loader.want(position());
    return () => { loader.cancel(); player.current.cueLoader = null; };
  }, [track?.uri]); // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => { // show the cues at the position; wake up when that changes
    let timer = null;
    const tick = () => {
      if (timer) clearTimeout(timer);
      timer = null;
      const t = position() - (latest.current.subtitleDelay ?? 0) / 1000;
      player.current.cueLoader?.want(t);
      const {active, next} = activeCues(cues, t);
      setShown(prev => (prev.length === active.length && prev.every((c, i) => c === active[i]) ? prev : active));
      if (next !== Infinity) {
        const ms = (next - t) / Math.max(0.1, latest.current.rate ?? 1) * 1000;
        timer = setTimeout(tick, Math.max(15, Math.min(ms + 5, 1000)));
      }
    };
    subtitleTick.current = tick;
    tick();
    return () => { if (timer) clearTimeout(timer); subtitleTick.current = null; };
  }, [cues, props.subtitleDelay]); // eslint-disable-line react-hooks/exhaustive-deps
  const shownText = shown.map(c => c.lines.map(l => l.map(r => r.text).join('')).join('\n')).join('\n');
  const lastShown = useRef('');
  useEffect(() => {
    if (shownText === lastShown.current) return;
    lastShown.current = shownText;
    latest.current.onTextTrackDataChanged?.({subtitleTracks: shownText});
  }, [shownText]);
  const [view, setView] = useState({width: 0, height: 0});

  // audio level: on load and on every change (the media server's 0..100)
  useEffect(() => {
    if (!mediaId) return;
    setMediaAudio(mediaId, volume, muted)
      .catch(e => latest.current.onMediaEvent?.({warning: {errorText: `setVolume: ${e.message}`}}));
  }, [mediaId, volume, muted]);
  useEffect(() => () => { if (mediaId) forgetMediaAudio(mediaId); }, [mediaId]);

  // how far it has loaded: NDL passes the media server's bufferRange on only on webOS 1, so it's
  // asked for here (webOS 2 and later send it to a subscriber, about twice a second)
  useEffect(() => {
    if (!mediaId) return undefined;
    return Luna.subscribe('luna://com.webos.media/subscribe', {mediaId}, reply => {
      const r = reply?.bufferRange;
      if (r && r.mediaId === mediaId && typeof r.endTime === 'number') player.current.playable = r.endTime;
    });
  }, [mediaId]);

  useEffect(() => {
    if (!mediaId || (rate === 1 && !player.current.rateSet)) return;
    player.current.rateSet = true;
    Luna.call('luna://com.webos.media/setPlayRate', {mediaId, playRate: rate, audioOutput: rate === 1})
      .catch(e => latest.current.onMediaEvent?.({warning: {errorText: `setPlayRate: ${e.message}`}}));
  }, [mediaId, rate]);

  const audioIndex = audioTrackIndex(audioTracks, selectedAudioTrack);
  useEffect(() => {
    // A stream's audio: NDL_MediaSelectTrack returns ok but the TV's adaptive pipeline then stalls
    // (webOS 6.5: before play, while playing, or paused). It is loaded with the track (playUri).
    if (!mediaId || isStream(uri) || audioIndex < 0 || audioIndex === player.current.audioIndex) return;
    player.current.audioIndex = audioIndex;
    if (!Media.selectTrack?.(player.current.slot, 'audio', audioIndex))
      latest.current.onMediaEvent?.({warning: {errorText: `audio track ${audioIndex} could not be selected`}});
  }, [mediaId, audioIndex, uri]);

  return (
    <VideoSurface {...rest} sourceWidth={sourceSize.width} sourceHeight={sourceSize.height} mediaSlot={mediaSlot}
      resizeMode={resizeMode}
      onLayout={e => { setView(e.nativeEvent.layout); onLayout?.(e); }}
      onVideoWindow={e => setWindowId(e.nativeEvent.windowId ?? '')}>
      {children}
      <Subtitles cues={shown} view={view} picture={pictureRect(view, sourceSize, resizeMode)} style={system?.style ? {...system.style, ...subtitleStyle} : subtitleStyle} />
    </VideoSurface>
  );
});

export default Video;
