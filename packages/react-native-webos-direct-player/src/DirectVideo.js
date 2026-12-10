// SPDX-License-Identifier: MIT
//
// <DirectVideo>: video played by feeding the TV's hardware decoders (native WebOSDirectPlayer), into
// the window react-native-webos keeps under this view. The props are <Video>'s where both have them.
import React, {forwardRef, useEffect, useImperativeHandle, useRef, useState} from 'react';
import {AppState, Image, StyleSheet, Text, TurboModuleRegistry, View} from 'react-native';
import {activateKeepAwake, deactivateKeepAwake, Luna} from 'react-native-webos-core';
import {activeCues, createCueLoader} from 'react-native-webos-core/Libraries/Components/Video/subtitles';
import VideoSurface from 'react-native-webos-core/Libraries/Components/Video/WebOSVideoSurfaceNativeComponent.webos.js';

const Native = TurboModuleRegistry.get('WebOSDirectPlayer');
const POLL = 200, POLL_SUBTITLES = 100; // ms

// What the TV can show: {dolbyVision, atmos}. Asked once.
let tvInfo;
function askTv() {
  const none = {dolbyVision: false, atmos: false};
  tvInfo ??= Promise.race([
    Luna.call('luna://com.webos.service.config/getConfigs', {configNames: ['tv.config.supportDolbyHDRContents', 'tv.config.supportDolbyTVATMOS', 'tv.hw.panelResolution']})
      .then(r => ({dolbyVision: r.configs?.['tv.config.supportDolbyHDRContents'] === true, atmos: r.configs?.['tv.config.supportDolbyTVATMOS'] === true,
        uhd: /^(UD|8K)/.test(r.configs?.['tv.hw.panelResolution'] ?? '')})),
    new Promise(done => setTimeout(done, 2000, none)),
  ]).catch(() => none);
  return tvInfo;
}

// Where a picture of width x height goes in a box (before webOS 5 the native player places it)
function placed(box, width, height, resizeMode) {
  if (resizeMode === 'stretch' || !width || !height) return box;
  const scale = Math.min(box.w / width, box.h / height);
  const w = width * scale, h = height * scale;
  return {x: box.x + (box.w - w) / 2, y: box.y + (box.h - h) / 2, w, h};
}

// Where a subtitle's canvas goes, over a picture that is at `at` (x, y, w, h)
function canvasPlace(at, canvas) {
  if (!at.w || !at.h) return {x: at.x, y: at.y, sx: 0, sy: 0};
  let sx = at.w / canvas.width, sy = at.h / canvas.height;
  // HD ones are the disc's whole frame, though the film's black bars may be cut off; SD ones have
  // pixels that aren't square
  if (canvas.width >= 1280) sx = sy = Math.max(sx, sy);
  return {x: at.x + (at.w - canvas.width * sx) / 2, y: at.y + (at.h - canvas.height * sy) / 2, sx, sy};
}

/** {supported: true}, or {supported: false, reason}. */
export function directVideoSupport() {
  if (!Native) return {supported: false, reason: 'the native module is not in this app'};
  const reason = Native.available();
  return reason ? {supported: false, reason} : {supported: true};
}

// {type: 'index' | 'language' | 'title' | 'disabled', value} -> one of `tracks`, or undefined
function pick(tracks, selected) {
  if (!selected) return undefined;
  const {type, value} = selected;
  if (type === 'index') return tracks[value];
  if (type === 'title') return tracks.find(t => t.title === value);
  if (type === 'language') return tracks.find(t => t.language.toLowerCase().split('-')[0] === String(value).toLowerCase().split('-')[0]);
  return undefined;
}

// Subtitles that are pictures. Those before stay until the new ones have loaded, not to flicker.
function Pictures({screen, canvas}) {
  const loaded = useRef(new Set());
  const before = useRef([]);
  const [, again] = useState(0);
  const list = screen?.list ?? [];
  const ready = list.every(i => loaded.current.has(i.uri));
  if (ready) {
    before.current = list;
    loaded.current = new Set(list.map(i => i.uri));
  }
  const all = ready ? list : [...before.current.filter(b => !list.some(i => i.uri === b.uri)), ...list];
  const done = uri => { loaded.current.add(uri); again(n => n + 1); };
  return all.map(i => (
    <Image key={i.uri} source={{uri: i.uri}} resizeMode="stretch" fadeDuration={0} onLoad={() => done(i.uri)} onError={() => done(i.uri)}
      style={{position: 'absolute', left: canvas.x + i.x * canvas.sx, top: canvas.y + i.y * canvas.sy, width: i.width * canvas.sx, height: i.height * canvas.sy}} />
  ));
}

const DirectVideo = forwardRef(function DirectVideo(
  {source, paused = false, resizeMode = 'contain', selectedAudioTrack, selectedTextTrack, textTracks, maxHeight, maxBitrate, rate = 1, losslessStereo = false, audioDelay, subtitleDelay = 0,
    subtitleStyle, onLoad, onProgress, onEnd, onError, onBuffer, onSeek, progressUpdateInterval = 250, children, ...rest}, ref) {
  const [windowId, setWindowId] = useState(null);
  const [tv, setTv] = useState(null);
  const surface = useRef(null);
  const [player, setPlayer] = useState(null); // native id
  const [tracks, setTracks] = useState(null); // once loaded
  const [playing, setPlaying] = useState(false);
  const [text, setText] = useState('');
  const [pictures, setPictures] = useState('null'); // JSON
  const [box, setBox] = useState({w: 0, h: 0});
  const [cues, setCues] = useState([]); // a subtitle file's
  const position = useRef(0);
  const [active, setActive] = useState(AppState.currentState !== 'background');
  const props = useRef();
  props.current = {paused, active, rate, files: textTracks ?? [], onLoad, onProgress, onEnd, onError, onBuffer, onSeek, progressUpdateInterval};
  const uri = source?.uri;
  const headers = JSON.stringify(source?.headers ?? {});
  const start = useRef(0);
  const current = useRef({subtitles: false, cues: null});
  start.current = (source?.startPosition ?? 0) / 1000;

  useEffect(() => {
    const sub = AppState.addEventListener('change', s => setActive(s !== 'background'));
    return () => sub.remove();
  }, []);

  useEffect(() => {
    let here = true;
    askTv().then(t => here && setTv(t));
    return () => { here = false; };
  }, []);

  // one native player per source
  useEffect(() => {
    if (!uri || windowId === null || !tv) return undefined;
    const fail = errorText => props.current.onError?.({error: {errorText}});
    const support = directVideoSupport();
    if (!support.supported || (!windowId && Native.needsWindow())) {
      fail(support.reason ?? 'the TV gave no video window');
      return undefined;
    }
    let id;
    try {
      id = Native.create(JSON.stringify({uri, headers: JSON.parse(headers), windowId, ...tv, maxHeight: maxHeight ?? 0, maxBitrate: maxBitrate ?? 0, lossless: losslessStereo, audioDelay}));
    } catch (e) {
      fail(e.message);
      return undefined;
    }
    let timer, every = POLL;
    let loaded = false, finished = false, buffering = null, reported = 0;
    const poll = () => {
      const s = JSON.parse(Native.status(id));
      const p = props.current;
      const ready = !['Idle', 'Opening', 'Error', 'Stopped'].includes(s.state);
      if (ready && !loaded) {
        loaded = true;
        const all = JSON.parse(Native.tracks(id));
        const of = type => all.filter(t => t.type === type).map((t, index) => ({...t, stream: t.index, index}));
        const found = {video: of('video'), audio: of('audio'), text: of('text').filter(t => t.shown).map((t, index) => ({...t, index}))};
        // subtitle files come after those inside
        found.text.push(...p.files.map((f, i) => ({codec: '', language: f.language ?? '', title: f.title ?? '', default: false, file: f, index: found.text.length + i})));
        setTracks(found);
        Native.setSpeed(id, p.rate);
        if (start.current > 0) Native.seek(id, start.current);
        if (!p.paused && p.active) Native.play(id);
        p.onLoad?.({duration: s.duration ?? 0, currentTime: start.current, naturalSize: {width: found.video[0]?.width ?? 0, height: found.video[0]?.height ?? 0},
          videoTracks: found.video, audioTracks: found.audio, textTracks: found.text});
      }
      const waiting = s.buffering || s.state === 'Opening' || s.state === 'Seeking';
      if (waiting !== buffering) {
        buffering = waiting;
        p.onBuffer?.({isBuffering: waiting});
      }
      setPlaying(s.state === 'Playing');
      position.current = s.position ?? 0;
      setText(current.current.cues ? activeCues(current.current.cues, position.current - current.current.delay).active.map(c => c.lines.map(l => l.map(r => r.text).join('')).join('\n')).join('\n') : s.text);
      setPictures(JSON.stringify(s.pictures));
      const wait = current.current.subtitles ? POLL_SUBTITLES : POLL;
      if (wait !== every) { clearInterval(timer); timer = setInterval(poll, every = wait); }
      if (s.state === 'Error' && !finished) {
        finished = true;
        fail(s.error || 'Playback failed');
      } else if (s.state === 'Ended') {
        if (!finished) p.onEnd?.();
        finished = true;
      } else if (ready) {
        finished = false; // playing again after a seek back
        if (s.position != null && Date.now() - reported >= p.progressUpdateInterval - POLL / 2) {
          reported = Date.now();
          p.onProgress?.({currentTime: s.position, playableDuration: Math.max(s.position, s.loaded ?? 0), seekableDuration: s.duration ?? 0});
        }
      }
    };
    timer = setInterval(poll, every);
    setPlayer(id);
    return () => {
      clearInterval(timer);
      setPlayer(null);
      setTracks(null);
      setPlaying(false);
      setText('');
      setPictures('null');
      Native.destroy(id);
    };
  }, [uri, headers, windowId, tv, maxHeight, maxBitrate, losslessStereo, audioDelay]);

  // in the background the decoder goes back to the TV
  const loaded = player !== null && tracks !== null;
  useEffect(() => {
    if (!loaded) return;
    if (!active) Native.release(player);
    else if (paused) Native.pause(player);
    else Native.play(player);
  }, [loaded, player, paused, active]);
  useEffect(() => { if (loaded) Native.setSpeed(player, rate); }, [loaded, player, rate]);
  const audio = tracks ? pick(tracks.audio, selectedAudioTrack)?.stream : undefined;
  useEffect(() => { if (loaded && audio !== undefined) Native.setAudioTrack(player, audio); }, [loaded, player, audio]);
  const textTrack = tracks ? pick(tracks.text, selectedTextTrack) : undefined;
  const subtitle = textTrack?.stream ?? -1;
  const file = textTrack?.file?.uri, fileType = textTrack?.file?.type;
  useEffect(() => {
    setCues([]);
    if (!file) return undefined;
    const loader = createCueLoader({uri: file, type: fileType}, setCues, () => console.warn('[direct] a subtitle file could not be loaded'));
    return () => loader.cancel();
  }, [file, fileType]);
  current.current = {subtitles: !!textTrack, cues: file ? cues : null, delay: subtitleDelay / 1000};
  useEffect(() => { if (loaded) Native.setSubtitleDelay?.(player, subtitleDelay / 1000); }, [loaded, player, subtitleDelay]);
  useEffect(() => { if (loaded) Native.setSubtitleTrack(player, subtitle); }, [loaded, player, subtitle]);
  useEffect(() => {
    if (!playing) return undefined;
    const tag = `direct-video-${player}`;
    activateKeepAwake(tag);
    return () => deactivateKeepAwake(tag);
  }, [playing, player]);

  useImperativeHandle(ref, () => ({
    seek: seconds => {
      if (player === null) return;
      Native.seek(player, seconds);
      props.current.onSeek?.({seekTime: seconds, currentTime: seconds});
    },
  }), [player]);

  const video = tracks?.video[0];
  const place = () => {
    if (player === null || !video || Native.needsWindow()) return;
    surface.current?.measureInWindow((x, y, w, h) => {
      const at = placed({x, y, w, h}, video.width, video.height, resizeMode);
      Native.setArea(player, [at.x, at.y, at.w, at.h].map(Math.round).join(','));
    });
  };
  useEffect(place, [player, video, resizeMode]);
  const screen = JSON.parse(pictures);
  const canvas = screen && canvasPlace(placed({x: 0, y: 0, ...box}, video?.width, video?.height, resizeMode), screen);
  return (
    <VideoSurface {...rest} ref={surface} onLayout={e => { rest.onLayout?.(e); const {width: w, height: h} = e.nativeEvent.layout; setBox({w, h}); place(); }} sourceWidth={video?.width ?? 0} sourceHeight={video?.height ?? 0} mediaSlot={-1} resizeMode={resizeMode}
      onVideoWindow={e => setWindowId(e.nativeEvent.windowId ?? '')}>
      <Pictures screen={screen} canvas={canvas} />
      {children}
      {text ? (
        <View pointerEvents="none" style={[styles.subtitles, {paddingBottom: subtitleStyle?.paddingBottom ?? 60}]}>
          <Text style={[styles.subtitle, subtitleStyle, {paddingBottom: 0}]}>{text}</Text>
        </View>
      ) : null}
    </VideoSurface>
  );
});

const styles = StyleSheet.create({
  subtitles: {position: 'absolute', left: 0, right: 0, bottom: 0, alignItems: 'center'},
  subtitle: {color: '#fff', fontSize: 48, textAlign: 'center', maxWidth: '80%', textShadowColor: '#000', textShadowOffset: {width: 2, height: 2}, textShadowRadius: 4},
});

export default DirectVideo;
