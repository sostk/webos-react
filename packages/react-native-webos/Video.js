// <Video> for webOS: plays a URL through the TV's media server (com.webos.media) into an exported
// video window that the runtime keeps positioned over this view.
//
//   <Video source={{uri}} style={{width: 960, height: 540}} paused={false} repeat
//          onLoad={({duration, naturalSize}) => ...} onProgress={({currentTime}) => ...}
//          onEnd={...} onError={e => ...} onBuffer={({isBuffering}) => ...} ref={ref} />
//   ref.current.seek(seconds)
import React, {forwardRef, useCallback, useEffect, useImperativeHandle, useRef, useState} from 'react';
import {Platform} from 'react-native';
import VideoSurface from './Libraries/Components/Video/WebOSVideoSurfaceNativeComponent.webos.js';
import {Luna} from './luna';

const MEDIA = 'luna://com.webos.media';

const Video = forwardRef(function Video(props, ref) {
  const {source, paused = false, repeat = false, onLoad, onProgress, onEnd, onError, onBuffer, onMediaEvent, ...rest} = props;
  const uri = source?.uri;
  const [windowId, setWindowId] = useState(null);
  const [sourceSize, setSourceSize] = useState({width: 0, height: 0}); // the window is placed once known
  const media = useRef({id: null, loaded: false, duration: 0});
  const latest = useRef(props);
  latest.current = props;

  const call = useCallback((method, params) =>
    media.current.id ? Luna.call(`${MEDIA}/${method}`, {mediaId: media.current.id, ...params}) : Promise.resolve(), []);

  useImperativeHandle(ref, () => ({
    seek: seconds => call('seek', {position: Math.round(seconds * 1000)}),
    play: () => call('play'),
    pause: () => call('pause'),
  }), [call]);

  // load when the window is ready; unload on change/unmount
  useEffect(() => {
    if (windowId == null || !uri) return undefined;
    let cancelled = false;
    let unsubscribe = () => {};
    const appId = Platform.constants.appId;
    Luna.call(`${MEDIA}/load`, {uri, type: 'media', payload: {option: {appId, windowId: windowId || undefined}}})
      .then(r => {
        if (cancelled) return Luna.call(`${MEDIA}/unload`, {mediaId: r.mediaId});
        media.current = {id: r.mediaId, loaded: false, duration: 0};
        unsubscribe = Luna.subscribe(`${MEDIA}/subscribe`, {mediaId: r.mediaId}, event => {
          const p = latest.current;
          p.onMediaEvent?.(event);
          if (event.loadCompleted) {
            media.current.loaded = true;
            if (!p.paused) call('play');
          }
          if (event.sourceInfo) {
            const program = event.sourceInfo.programInfo?.[0] ?? {};
            const v = program.videoTrackInfo?.[0] ?? {};
            media.current.duration = (program.duration ?? event.sourceInfo.duration ?? 0) / 1000;
            if (v.width && v.height) setSourceSize({width: v.width, height: v.height});
            p.onLoad?.({duration: media.current.duration, naturalSize: {width: v.width ?? 0, height: v.height ?? 0}});
          }
          if (event.currentTime) {
            p.onProgress?.({currentTime: (event.currentTime.currentTime ?? 0) / 1000, duration: media.current.duration});
          }
          if (event.bufferingStart) p.onBuffer?.({isBuffering: true});
          if (event.bufferingEnd) p.onBuffer?.({isBuffering: false});
          if (event.endOfStream) {
            if (p.repeat) call('seek', {position: 0}).then(() => call('play'));
            else p.onEnd?.();
          }
          if (event.error) p.onError?.({error: event.error});
        });
      })
      .catch(e => latest.current.onError?.({error: e.response ?? {errorText: e.message}}));
    return () => {
      cancelled = true;
      unsubscribe();
      const id = media.current.id;
      media.current = {id: null, loaded: false, duration: 0};
      if (id) Luna.call(`${MEDIA}/unload`, {mediaId: id}).catch(() => {});
    };
  }, [windowId, uri, call]);

  useEffect(() => {
    if (media.current.loaded) call(paused ? 'pause' : 'play');
  }, [paused, call]);

  return <VideoSurface {...rest} sourceWidth={sourceSize.width} sourceHeight={sourceSize.height} onVideoWindow={e => setWindowId(e.nativeEvent.windowId ?? '')} />;
});

export default Video;
