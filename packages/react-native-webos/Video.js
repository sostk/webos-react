// <Video> for webOS, played the way LG's flutter-webos video_player plugin plays it: through LG's
// NDL media library (native WebOSMediaPlayer module) into an exported video window that the
// runtime keeps positioned over this view, with the UI cleared to transparent above it.
//
//   <Video source={{uri}} style={{width: 960, height: 540}} paused={false} repeat
//          onLoad={({duration, naturalSize}) => ...} onProgress={({currentTime}) => ...}
//          onEnd={...} onError={e => ...} onBuffer={({isBuffering}) => ...} ref={ref}
//          resizeMode="contain" | "cover" | "stretch" volume={0..1} muted rate={1} />
//   ref.current.seek(seconds)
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
    onLoad, onProgress, onEnd, onError, onBuffer, onMediaEvent, ...rest} = props;
  const [mediaId, setMediaId] = useState(null); // the media server's id, once the player has loaded
  const uri = source?.uri;
  const [windowId, setWindowId] = useState(null);
  const [sourceSize, setSourceSize] = useState({width: 0, height: 0}); // the window is placed once known
  const [mediaSlot, setMediaSlot] = useState(-1);
  const player = useRef({slot: -1, loaded: false, duration: 0});
  const latest = useRef(props);
  latest.current = props;

  useImperativeHandle(ref, () => ({
    seek: seconds => Media?.seek(player.current.slot, Math.round(seconds * 1000)),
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
    player.current = {slot, loaded: false, duration: 0};
    setMediaSlot(slot);
    const sub = DeviceEventEmitter.addListener('webosMediaEvent', ({slot: s, event}) => {
      if (s !== slot || typeof event !== 'object' || event == null) return;
      const p = latest.current;
      p.onMediaEvent?.(event);
      const id = Object.values(event)[0]?.mediaId ?? event.mediaId;
      if (event.loadCompleted) {
        if (id) setMediaId(id);
        player.current.loaded = true;
        if (!p.paused) Media.play(slot);
      } else if (event.sourceInfo) {
        const program = event.sourceInfo.programInfo?.[0] ?? {};
        const v = program.videoTrackInfo?.[0] ?? {};
        player.current.duration = (program.duration ?? 0) / 1000;
        if (v.width && v.height) setSourceSize({width: v.width, height: v.height});
        p.onLoad?.({duration: player.current.duration, naturalSize: {width: v.width ?? 0, height: v.height ?? 0}});
      } else if (event.videoInfo?.width && event.videoInfo?.height) {
        setSourceSize({width: event.videoInfo.width, height: event.videoInfo.height});
      } else if (event.currentTime) {
        p.onProgress?.({currentTime: (event.currentTime.currentTime ?? 0) / 1000, duration: player.current.duration});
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
      sub.remove();
      Media.unload(slot);
      Media.release(slot);
      player.current = {slot: -1, loaded: false, duration: 0};
      setMediaSlot(-1);
      setMediaId(null);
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

  return (
    <VideoSurface {...rest} sourceWidth={sourceSize.width} sourceHeight={sourceSize.height} mediaSlot={mediaSlot}
      resizeMode={resizeMode}
      onVideoWindow={e => setWindowId(e.nativeEvent.windowId ?? '')} />
  );
});

export default Video;
