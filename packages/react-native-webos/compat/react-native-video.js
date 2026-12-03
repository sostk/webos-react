// react-native-video for webOS: the library's API (v6) on react-native-webos's <Video>, which
// plays through LG's media server and already takes the same props and events (source, paused,
// repeat, resizeMode, volume, muted, rate, textTracks, selectedTextTrack, selectedAudioTrack,
// onLoad, onProgress, onEnd, onError, onBuffer, onSeek). Adds the library's ref methods and its
// remaining events. The enums (ResizeMode, TextTrackType, ...) are the library's own.
// Swapped in for 'react-native-video' by react-native-webos/metro when bundling for webOS.
import React, {forwardRef, useEffect, useImperativeHandle, useRef, useState} from 'react';
import {Image, View} from 'react-native';
import WebOSVideo from '../Video';

export * from 'react-native-video/lib/types';

const unsupported = name => () => console.warn(`react-native-video: ${name} is not supported on webOS`);

const Video = forwardRef(function Video(props, ref) {
  const {source, paused = false, volume = 1, onLoad, onProgress, onEnd, onPlaybackStateChanged, onReadyForDisplay,
    onLoadStart, onVolumeChange, onPlaybackRateChange, poster, renderPoster, posterResizeMode, style, ...rest} = props;
  const inner = useRef(null);
  const position = useRef(0);
  const [overridePaused, setOverridePaused] = useState(null); // ref.pause() / resume() until `paused` changes
  const [overrideVolume, setOverrideVolume] = useState(null);
  const [overrideSource, setOverrideSource] = useState(null);
  const [loaded, setLoaded] = useState(false);
  const lastPaused = useRef(paused);
  if (lastPaused.current !== paused) { lastPaused.current = paused; if (overridePaused !== null) setOverridePaused(null); }
  const playing = !(overridePaused ?? paused);

  const stateCallback = useRef(onPlaybackStateChanged);
  stateCallback.current = onPlaybackStateChanged;
  useEffect(() => {
    if (loaded) stateCallback.current?.({isPlaying: playing, isSeeking: false});
  }, [playing, loaded]);

  useImperativeHandle(ref, () => ({
    seek: time => inner.current?.seek(time),
    resume: () => setOverridePaused(false),
    pause: () => setOverridePaused(true),
    setVolume: v => { setOverrideVolume(v); onVolumeChange?.({volume: v}); },
    getCurrentPosition: () => Promise.resolve(position.current),
    setSource: s => setOverrideSource(s ?? null),
    // the video is a full-screen app's own view on a TV: there is no separate player to present
    presentFullscreenPlayer: () => {},
    dismissFullscreenPlayer: () => {},
    setFullScreen: () => {},
    save: () => Promise.reject(new Error('react-native-video: save is not supported on webOS')),
    enterPictureInPicture: unsupported('picture in picture'),
    exitPictureInPicture: () => {},
    restoreUserInterfaceForPictureInPictureStopCompleted: () => {},
  }), [onVolumeChange]);

  const src = overrideSource ?? source;
  const srcObject = typeof src === 'number' ? Image.resolveAssetSource(src) : src;
  const showPoster = !loaded && (poster || renderPoster);
  return (
    <View style={style}>
      <WebOSVideo
        {...rest}
        ref={inner}
        key={srcObject?.uri}
        source={srcObject}
        paused={!playing}
        volume={overrideVolume ?? volume}
        style={{flex: 1}}
        onLoad={e => {
          setLoaded(true);
          onLoadStart?.({isNetwork: /^https?:/.test(srcObject?.uri ?? ''), type: srcObject?.type ?? '', uri: srcObject?.uri ?? ''});
          onLoad?.({currentTime: 0, textTracks: [], ...e, naturalSize: {orientation: 'landscape', ...e.naturalSize}});
          onReadyForDisplay?.();
        }}
        onProgress={e => {
          position.current = e.currentTime;
          onProgress?.({playableDuration: e.duration, seekableDuration: e.duration, ...e});
        }}
        onEnd={() => { onEnd?.(); onPlaybackStateChanged?.({isPlaying: false, isSeeking: false}); }}
      />
      {showPoster ? (
        <View style={{position: 'absolute', left: 0, right: 0, top: 0, bottom: 0}} pointerEvents="none">
          {renderPoster ? renderPoster() : (
            <Image source={typeof poster === 'string' ? {uri: poster} : poster?.source ?? poster}
                   resizeMode={posterResizeMode ?? poster?.resizeMode ?? 'contain'} style={{flex: 1}} />
          )}
        </View>
      ) : null}
    </View>
  );
});

export {Video};
export const VideoDecoderProperties = {
  getWidevineLevel: () => Promise.resolve(0),
  isCodecSupported: () => Promise.resolve('unsupported'),
  isHEVCSupported: () => Promise.resolve('supported'),
};
export default Video;
