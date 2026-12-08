// expo-video's VideoView on webOS (in place of expo-video/build/VideoView.js, which renders the
// native ExpoVideo view): the player (compat/expo-modules/ExpoVideo.js) played by
// react-native-webos's <Video>, the TV's media player, filling the view. With nativeControls (the
// default, as in expo-video) the remote's media keys control it: play, pause, play/pause, stop,
// fast-forward and rewind (10 s). There are no on-screen controls, fullscreen or picture in
// picture: size the view (1920×1080 is the whole screen). Swapped in by react-native-webos/metro.
import React, {PureComponent, createRef, forwardRef, useEffect, useImperativeHandle, useReducer, useRef} from 'react';
import {StyleSheet, View} from 'react-native';
import Video from 'react-native-webos-core/Video';
import {useTVEventHandler} from 'react-native-webos-core/tvEvents';

export function isPictureInPictureSupported() {
  return false;
}

const RESIZE = {contain: 'contain', cover: 'cover', fill: 'stretch'};
const SKIP = 10; // seconds, fast-forward and rewind

const PlayerView = forwardRef(function PlayerView(props, ref) {
  const {player, nativeControls = true, contentFit = 'contain', onFirstFrameRender, style, children, ...rest} = props;
  const [, update] = useReducer(n => n + 1, 0);
  const video = useRef(null);
  const firstFrame = useRef(false);
  const view = useRef(null);
  view.current ??= {seek: t => video.current?.seek(t), update};
  useEffect(() => {
    if (!player?._attach) return undefined;
    const v = view.current;
    player._attach(v);
    return () => player._detach(v);
  }, [player]);
  useImperativeHandle(ref, () => ({
    enterFullscreen: async () => {},
    exitFullscreen: async () => {},
    startPictureInPicture: async () => { throw new Error('Picture in picture is not available on webos'); },
    stopPictureInPicture: async () => {},
  }), []);

  const primary = !!player?._isPrimary?.(view.current);
  useTVEventHandler(event => {
    if (!primary || !nativeControls || event.eventKeyAction !== 0) return;
    switch (event.eventType) {
      case 'play': player.play(); break;
      case 'pause': case 'stop': player.pause(); break;
      case 'playPause': player.playing ? player.pause() : player.play(); break;
      case 'fastForward': player.seekBy(SKIP); break;
      case 'rewind': player.seekBy(-SKIP); break;
      default: break;
    }
  });

  const p = primary ? player._videoProps() : null;
  return (
    <View style={[styles.box, style]} {...rest}>
      {p?.uri != null && (
        <Video
          ref={video}
          style={StyleSheet.absoluteFill}
          source={{uri: p.uri, drm: p.drm, headers: p.headers}}
          paused={p.paused}
          muted={p.muted}
          volume={p.volume}
          rate={p.rate}
          repeat={p.repeat}
          resizeMode={RESIZE[contentFit] ?? 'contain'}
          selectedTextTrack={p.selectedTextTrack}
          selectedAudioTrack={p.selectedAudioTrack}
          onLoad={e => player._onLoad(e)}
          onProgress={e => {
            player._onProgress(e);
            if (!firstFrame.current) {
              firstFrame.current = true;
              onFirstFrameRender?.();
            }
          }}
          onSeek={e => player._onSeek(e)}
          onBuffer={e => player._onBuffer(e)}
          onEnd={() => player._onEnd()}
          onError={e => player._onError(e)}
          onTextTracks={e => player._onTextTracks(e)}
        />
      )}
      {children}
    </View>
  );
});

export class VideoView extends PureComponent {
  nativeRef = createRef();
  async enterFullscreen() { return this.nativeRef.current?.enterFullscreen(); }
  async exitFullscreen() { return this.nativeRef.current?.exitFullscreen(); }
  async startPictureInPicture() { return this.nativeRef.current?.startPictureInPicture(); }
  async stopPictureInPicture() { return this.nativeRef.current?.stopPictureInPicture(); }
  render() {
    return <PlayerView {...this.props} ref={this.nativeRef} />;
  }
}

const styles = StyleSheet.create({
  box: {overflow: 'hidden'},
});
