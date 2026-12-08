// The player: react-native-video (webOS: LG's media pipeline), controlled with the remote.
// OK / Play / Pause toggle, ◀ ▶ and Rewind / Fast-forward seek 10 s, ▲ ▼ show the controls,
// Stop and BACK leave. The position is saved every 5 s and on leaving (Continue watching).
import React, {useEffect, useRef, useState} from 'react';
import {ActivityIndicator, StyleSheet, Text, View} from 'react-native';
import Video from 'react-native-video';
import {useTVEventHandler} from 'react-native-webos-core';
import {videoById} from '../catalog';
import {saveProgress} from '../store';
import {colors} from '../ui';

const clock = s => {
  s = Math.max(0, Math.floor(s));
  const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sec = String(s % 60).padStart(2, '0');
  return h ? `${h}:${String(m).padStart(2, '0')}:${sec}` : `${m}:${sec}`;
};

export default function Player({navigation, route}) {
  const video = videoById(route.params.id);
  const from = route.params.from ?? 0;
  const ref = useRef(null);
  const [paused, setPaused] = useState(false);
  const [time, setTime] = useState({current: 0, duration: 0});
  const [buffering, setBuffering] = useState(true);
  const [error, setError] = useState(null);
  const [controls, setControls] = useState(true);
  const hideTimer = useRef(null);
  const last = useRef({current: 0, duration: 0, saved: 0});

  const showControls = () => {
    setControls(true);
    clearTimeout(hideTimer.current);
    hideTimer.current = setTimeout(() => setControls(false), 4000);
  };
  useEffect(() => { showControls(); return () => clearTimeout(hideTimer.current); }, []); // eslint-disable-line
  useEffect(() => () => saveProgress(video.id, last.current.current, last.current.duration), [video.id]);
  useEffect(() => { if (paused) { setControls(true); clearTimeout(hideTimer.current); } else showControls(); }, [paused]); // eslint-disable-line

  const seekBy = delta => {
    const target = Math.max(0, Math.min(last.current.duration || Infinity, last.current.current + delta));
    ref.current?.seek(target);
    last.current.current = target;
    setTime(t => ({...t, current: target}));
    showControls();
  };

  useTVEventHandler(evt => {
    if (evt.eventKeyAction !== 0) return; // key downs (and their repeats)
    switch (evt.eventType) {
      case 'select': case 'playPause': setPaused(p => !p); break;
      case 'play': setPaused(false); break;
      case 'pause': setPaused(true); break;
      case 'left': case 'rewind': seekBy(-10); break;
      case 'right': case 'fastForward': seekBy(10); break;
      case 'up': case 'down': showControls(); break;
      case 'stop': navigation.goBack(); break;
    }
  });

  const ratio = time.duration > 0 ? time.current / time.duration : 0;
  return (
    <View style={styles.root}>
      <Video ref={ref} source={{uri: video.uri}} style={StyleSheet.absoluteFill} resizeMode="contain" paused={paused}
        onLoad={e => {
          last.current.duration = e.duration;
          setTime({current: from, duration: e.duration});
          if (from > 0) ref.current?.seek(from);
          setBuffering(false);
        }}
        onProgress={e => {
          last.current.current = e.currentTime;
          setTime(t => ({...t, current: e.currentTime}));
          if (Math.abs(e.currentTime - last.current.saved) >= 5) {
            last.current.saved = e.currentTime;
            saveProgress(video.id, e.currentTime, last.current.duration);
          }
        }}
        onBuffer={e => setBuffering(e.isBuffering)}
        onEnd={() => { last.current.current = last.current.duration; navigation.goBack(); }}
        onError={e => setError(e?.error?.errorString ?? e?.error?.message ?? JSON.stringify(e))} />
      {buffering && !error && <ActivityIndicator size="large" color={colors.accent} style={styles.spinner} />}
      {error && (
        <View style={styles.error}>
          <Text style={styles.errorTitle}>This video can't be played</Text>
          <Text style={styles.errorText}>{error}</Text>
          <Text style={styles.errorText}>Press BACK to return.</Text>
        </View>
      )}
      {controls && !error && (
        <View style={styles.controls}>
          <Text style={styles.title}>{video.title}</Text>
          <View style={styles.bar}>
            <Text style={styles.state}>{paused ? '❚❚' : '▶'}</Text>
            <Text style={styles.clock}>{clock(time.current)}</Text>
            <View style={styles.track}><View style={[styles.fill, {width: `${ratio * 100}%`}]} /></View>
            <Text style={styles.clock}>{clock(time.duration)}</Text>
          </View>
          <Text style={styles.hint}>OK pause · ◀ ▶ 10 s · BACK to leave</Text>
        </View>
      )}
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#000'},
  spinner: {position: 'absolute', top: 510, left: 930},
  controls: {position: 'absolute', left: 0, right: 0, bottom: 0, paddingHorizontal: 96, paddingBottom: 56, paddingTop: 40,
             backgroundColor: 'rgba(0,0,0,0.55)'},
  title: {color: colors.text, fontSize: 40, fontWeight: '700'},
  bar: {flexDirection: 'row', alignItems: 'center', marginTop: 20},
  state: {color: colors.text, fontSize: 32, width: 56},
  clock: {color: colors.text, fontSize: 26, width: 130, textAlign: 'center'},
  track: {flex: 1, height: 8, borderRadius: 4, backgroundColor: 'rgba(255,255,255,0.3)', marginHorizontal: 12},
  fill: {height: 8, borderRadius: 4, backgroundColor: colors.accent},
  hint: {color: colors.dim, fontSize: 22, marginTop: 14},
  error: {position: 'absolute', top: 380, left: 360, width: 1200, padding: 40, borderRadius: 16, backgroundColor: colors.panel},
  errorTitle: {color: colors.text, fontSize: 40, fontWeight: '700'},
  errorText: {color: colors.dim, fontSize: 26, marginTop: 12},
});
