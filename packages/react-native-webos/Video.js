// <Video> for webOS, played the way LG's flutter-webos video_player plugin plays it: through LG's
// NDL media library (native WebOSMediaPlayer module) into an exported video window that the
// runtime keeps positioned over this view, with the UI cleared to transparent above it.
//
//   <Video source={{uri}} style={{width: 960, height: 540}} paused={false} repeat
//          onLoad={({duration, naturalSize}) => ...} onProgress={({currentTime}) => ...}
//          onEnd={...} onError={e => ...} onBuffer={({isBuffering}) => ...} ref={ref}
//          onSeek={({currentTime, seekTime}) => ...}
//          resizeMode="contain" | "cover" | "stretch" volume={0..1} muted rate={1}
//          selectedAudioTrack={{type: 'index' | 'language' | 'title', value}}
//          loadTimeout={30000} />
//   ref.current.seek(seconds)
//
// onLoad also lists the media's audio tracks: audioTracks [{index, language, title, codec, channels}].
// selectedAudioTrack switches tracks of progressive media (MP4, ...); not yet of HLS/DASH streams.
// loadTimeout (ms, 0 = none): if the media server neither loads the source nor reports an error in
// that time, the player is unloaded and onError gets {error: {errorCode: 'timeout', errorText}}.
//
// Volume, mute and rate go to LG's media server (com.webos.media setVolume / setPlayRate) by the
// player's mediaId. Before webOS 5 NDL has one global player (one <Video> at a time) and cannot
// crop, so cover shows the whole picture there.
//
// The app's appinfo.json needs "transparent": true (the video plane is under the UI surface).
import React, {forwardRef, useEffect, useImperativeHandle, useRef, useState} from 'react';
import {DeviceEventEmitter, Platform, TurboModuleRegistry} from 'react-native';
import {Luna} from './luna';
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
  if (/\.mpd(\?|$)/i.test(uri)) return 'MPEG-DASH';
  if (/m3u8/i.test(uri)) return 'HLS';
  return null;
}

const Video = forwardRef(function Video(props, ref) {
  const {source, paused = false, repeat = false, resizeMode = 'contain', volume = 1, muted = false, rate = 1,
    selectedAudioTrack, loadTimeout = 30000, onLoad, onProgress, onEnd, onError, onBuffer, onSeek, onMediaEvent,
    ...rest} = props;
  const [mediaId, setMediaId] = useState(null); // the media server's id, once the player has loaded
  const uri = source?.uri;
  const [windowId, setWindowId] = useState(null);
  const [sourceSize, setSourceSize] = useState({width: 0, height: 0}); // the window is placed once known
  const [mediaSlot, setMediaSlot] = useState(-1);
  const [audioTracks, setAudioTracks] = useState([]);
  const player = useRef({slot: -1, loaded: false, duration: 0});
  const latest = useRef(props);
  latest.current = props;

  useImperativeHandle(ref, () => ({
    seek: seconds => {
      if (player.current.slot < 0) return;
      player.current.seekTarget = seconds;
      Media?.seek(player.current.slot, Math.round(seconds * 1000));
    },
    play: () => Media?.play(player.current.slot),
    pause: () => Media?.pause(player.current.slot),
  }), []);

  useEffect(() => {
    if (windowId == null || !uri) return undefined;
    if (!Media) {
      latest.current.onError?.({error: {errorText: 'video playback is not available'}});
      return undefined;
    }
    const slot = Media.create(windowId);
    if (slot < 0) {
      latest.current.onError?.({error: {errorText: 'no media player available (NDL)'}});
      return undefined;
    }
    player.current = {slot, loaded: false, duration: 0, currentTime: 0, seekTarget: null};
    setMediaSlot(slot);
    let timer = null;
    const settle = () => { if (timer) { clearTimeout(timer); timer = null; } };
    const timeout = latest.current.loadTimeout ?? 30000;
    if (timeout > 0) {
      timer = setTimeout(() => {
        timer = null;
        if (player.current.loaded) return;
        player.current.timedOut = true; // a late load is ignored
        Media.unload(slot);
        latest.current.onError?.({error: {errorCode: 'timeout', errorText: `media did not load in ${timeout / 1000} s`}});
      }, timeout);
    }
    const sub = DeviceEventEmitter.addListener('webosMediaEvent', ({slot: s, event}) => {
      if (s !== slot || typeof event !== 'object' || event == null || player.current.timedOut) return;
      const p = latest.current;
      p.onMediaEvent?.(event);
      const id = Object.values(event)[0]?.mediaId ?? event.mediaId;
      if (event.loadCompleted) {
        settle();
        if (id) setMediaId(id);
        player.current.loaded = true;
        if (!p.paused) Media.play(slot);
      } else if (event.sourceInfo) {
        const program = event.sourceInfo.programInfo?.[0] ?? {};
        const v = program.videoTrackInfo?.[0] ?? {};
        player.current.duration = (program.duration ?? 0) / 1000;
        if (v.width && v.height) setSourceSize({width: v.width, height: v.height});
        const tracks = audioTracksOf(program);
        setAudioTracks(tracks);
        p.onLoad?.({duration: player.current.duration, naturalSize: {width: v.width ?? 0, height: v.height ?? 0},
          audioTracks: tracks});
      } else if (event.videoInfo?.width && event.videoInfo?.height) {
        setSourceSize({width: event.videoInfo.width, height: event.videoInfo.height});
      } else if (event.currentTime) {
        player.current.currentTime = (event.currentTime.currentTime ?? 0) / 1000;
        p.onProgress?.({currentTime: player.current.currentTime, duration: player.current.duration});
      } else if (event.seekDone) {
        const target = player.current.seekTarget;
        player.current.seekTarget = null;
        p.onSeek?.({currentTime: target ?? player.current.currentTime, seekTime: target ?? player.current.currentTime});
      } else if (event.bufferingStart) {
        p.onBuffer?.({isBuffering: true});
      } else if (event.bufferingEnd) {
        p.onBuffer?.({isBuffering: false});
      } else if (event.endOfStream) {
        if (p.repeat) {
          Media.seek(slot, 0);
          Media.play(slot);
        } else {
          p.onEnd?.();
        }
      } else if (event.error) {
        settle();
        p.onError?.({error: event.error});
      }
    });
    const transport = transportType(uri);
    const payload = {
      ...(transport ? {mediaTransportType: transport} : {}),
      option: {appId: Platform.constants.appId, ...(windowId ? {windowId} : {})},
    };
    if (!Media.load(slot, uri, JSON.stringify(payload))) latest.current.onError?.({error: {errorText: 'load failed'}});
    return () => {
      settle();
      sub.remove();
      Media.unload(slot);
      Media.release(slot);
      player.current = {slot: -1, loaded: false, duration: 0};
      setMediaSlot(-1);
      setMediaId(null);
      setAudioTracks([]);
    };
  }, [windowId, uri]);

  useEffect(() => {
    if (player.current.loaded) (paused ? Media.pause : Media.play)(player.current.slot);
  }, [paused]);

  // audio level: on load and on every change (the media server's 0..100)
  useEffect(() => {
    if (!mediaId) return;
    const level = muted ? 0 : Math.round(Math.max(0, Math.min(1, volume)) * 100);
    Luna.call('luna://com.webos.media/setVolume', {mediaId, volume: level})
      .catch(e => latest.current.onMediaEvent?.({warning: {errorText: `setVolume: ${e.message}`}}));
  }, [mediaId, volume, muted]);

  useEffect(() => {
    if (!mediaId || (rate === 1 && !player.current.rateSet)) return;
    player.current.rateSet = true;
    Luna.call('luna://com.webos.media/setPlayRate', {mediaId, playRate: rate, audioOutput: rate === 1})
      .catch(e => latest.current.onMediaEvent?.({warning: {errorText: `setPlayRate: ${e.message}`}}));
  }, [mediaId, rate]);

  const audioIndex = audioTrackIndex(audioTracks, selectedAudioTrack);
  useEffect(() => {
    if (!mediaId || audioIndex < 0 || audioIndex === player.current.audioIndex) return;
    player.current.audioIndex = audioIndex;
    // An HLS/DASH stream's alternate audio: NDL_MediaSelectTrack returns ok but the TV's adaptive
    // pipeline then stalls (webOS 6.5: before play, while playing, or paused). Left alone there.
    if (transportType(uri)) {
      latest.current.onMediaEvent?.({warning: {errorText: 'audio track selection is not supported for HLS/DASH yet'}});
      return;
    }
    if (!Media.selectTrack?.(player.current.slot, 'audio', audioIndex))
      latest.current.onMediaEvent?.({warning: {errorText: `audio track ${audioIndex} could not be selected`}});
  }, [mediaId, audioIndex, uri]);

  return (
    <VideoSurface {...rest} sourceWidth={sourceSize.width} sourceHeight={sourceSize.height} mediaSlot={mediaSlot}
      resizeMode={resizeMode}
      onVideoWindow={e => setWindowId(e.nativeEvent.windowId ?? '')} />
  );
});

export default Video;
