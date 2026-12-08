// Full-screen playback with TV controls. The overlay (title, seek bar, buttons) appears on any key
// and hides after a few seconds of playing. With it hidden, Left/Right seek and OK shows it.
// The remote's media keys (Play, Pause, Stop, Rewind, Fast-forward) work at all times; BACK leaves.
import React, {useCallback, useEffect, useRef, useState} from 'react';
import {ActivityIndicator, Animated, BackHandler, Modal, Pressable, ScrollView, StyleSheet, Text, View} from 'react-native';
import {Video, useTVEventHandler} from 'react-native-webos-core';
import {byId} from './catalog';
import {saveProgress} from './progress';
import {Button, C, CCIcon, FILL, PauseIcon, PlayIcon, RoundButton, SkipIcon, formatTime, useFocusState} from './ui';

const HIDE_AFTER = 5000;
const STEP = 10;

function SeekBar({current, duration, target, onFocusChange}) {
  const [focused, handlers] = useFocusState();
  const shown = target ?? current;
  const pct = duration > 0 ? Math.max(0, Math.min(1, shown / duration)) : 0;
  return (
    <Pressable focusable onFocus={() => { handlers.onFocus(); onFocusChange(true); }}
               onBlur={() => { handlers.onBlur(); onFocusChange(false); }} style={styles.seekHit}>
      <View style={[styles.seekTrack, focused && styles.seekTrackFocused]}>
        <View style={[styles.seekFill, {width: `${pct * 100}%`}]} />
      </View>
      <View style={[styles.seekKnob, focused && styles.seekKnobFocused, {left: `${pct * 100}%`}]} />
      {target != null ? (
        <View style={[styles.seekBubble, {left: `${pct * 100}%`}]}>
          <Text style={styles.seekBubbleText}>{formatTime(target)}</Text>
        </View>
      ) : null}
    </Pressable>
  );
}

function SubtitleMenu({visible, tracks, selected, onSelect, onClose}) {
  const options = [{key: 'system', label: 'Auto (TV setting)'}, {key: 'off', label: 'Off'},
                   ...tracks.map(t => ({key: `index:${t.index}`, label: t.title || t.language || `Track ${t.index + 1}`,
                                        sub: t.language}))];
  return (
    <Modal transparent visible={visible} animationType="fade" onRequestClose={onClose}>
      <View style={styles.menuBackdrop}>
        <View style={styles.menu}>
          <Text style={styles.menuTitle}>Subtitles</Text>
          <ScrollView contentContainerStyle={{paddingBottom: 40}}>
            {options.map((o, i) => (
              <MenuItem key={o.key} label={o.label} sub={o.sub} checked={selected === o.key}
                        preferred={selected === o.key || (i === 0 && !options.some(x => x.key === selected))}
                        onPress={() => { onSelect(o.key); onClose(); }} />
            ))}
          </ScrollView>
        </View>
      </View>
    </Modal>
  );
}

function MenuItem({label, sub, checked, preferred, onPress}) {
  const [focused, handlers] = useFocusState();
  return (
    <Pressable hasTVPreferredFocus={preferred} onPress={onPress} {...handlers}
               style={[styles.menuItem, focused && styles.menuItemFocused]}>
      <View style={[styles.radio, checked && styles.radioOn, focused && {borderColor: '#0b0f17'}]}>
        {checked ? <View style={[styles.radioDot, focused && {backgroundColor: '#0b0f17'}]} /> : null}
      </View>
      <Text style={[styles.menuLabel, focused && {color: '#0b0f17'}]}>{label}</Text>
      {sub ? <Text style={[styles.menuSub, focused && {color: '#334'}]}>{sub}</Text> : null}
    </Pressable>
  );
}

export default function Player({id, startAt = 0, onExit}) {
  const title = byId[id];
  const video = useRef(null);
  const [paused, setPaused] = useState(false);
  const [loaded, setLoaded] = useState(false);
  const [buffering, setBuffering] = useState(true);
  const [error, setError] = useState(null);
  const [attempt, setAttempt] = useState(0);
  const [current, setCurrent] = useState(startAt);
  const [duration, setDuration] = useState(0);
  const [seekTarget, setSeekTarget] = useState(null);
  const [controls, setControls] = useState(true);
  const [seekFocused, setSeekFocused] = useState(false);
  const [menu, setMenu] = useState(false);
  const [tracks, setTracks] = useState([]);
  const [subtitle, setSubtitle] = useState('system');
  const live = !!title.live;

  const pos = useRef({current: startAt, duration: 0});
  const hideTimer = useRef(null);
  const seekTimer = useRef(null);
  const fade = useRef(new Animated.Value(1)).current;

  // ---- the overlay ----
  const poke = useCallback(() => { // show it, and hide it again later if playing
    setControls(true);
    clearTimeout(hideTimer.current);
    hideTimer.current = setTimeout(() => setControls(false), HIDE_AFTER);
  }, []);
  useEffect(() => {
    Animated.timing(fade, {toValue: controls ? 1 : 0, duration: 250, useNativeDriver: true}).start();
  }, [controls, fade]);
  useEffect(() => { // stays up while paused, in the menu, or not playing yet
    if (paused || menu || !loaded || error) {
      clearTimeout(hideTimer.current);
      setControls(true);
    } else poke();
  }, [paused, menu, loaded, error, poke]);
  useEffect(() => () => { clearTimeout(hideTimer.current); clearTimeout(seekTimer.current); }, []);

  // ---- seeking: presses add up, the jump happens when they stop ----
  const seekBy = useCallback(delta => {
    if (live || !pos.current.duration) return;
    poke();
    setSeekTarget(prev => {
      const base = prev ?? pos.current.current;
      const next = Math.max(0, Math.min(pos.current.duration - 1, base + delta));
      clearTimeout(seekTimer.current);
      seekTimer.current = setTimeout(() => {
        video.current?.seek(next);
        pos.current.current = next;
        setCurrent(next);
        setSeekTarget(null);
      }, 700);
      return next;
    });
  }, [live, poke]);

  // ---- leaving ----
  const exit = useCallback(() => {
    if (!live) saveProgress(id, pos.current.current, pos.current.duration);
    onExit(id);
  }, [id, live, onExit]);
  useEffect(() => {
    const sub = BackHandler.addEventListener('hardwareBackPress', () => { exit(); return true; });
    return () => sub.remove();
  }, [exit]);
  useEffect(() => { // progress is kept as it plays, too
    if (live) return undefined;
    const t = setInterval(() => saveProgress(id, pos.current.current, pos.current.duration), 10000);
    return () => clearInterval(t);
  }, [id, live]);

  // ---- the remote ----
  useTVEventHandler(e => {
    if (e.eventKeyAction === 1 || menu) return; // key up; the menu handles its own keys
    switch (e.eventType) {
      case 'play': setPaused(false); poke(); break;
      case 'pause': setPaused(true); break;
      case 'playPause': setPaused(p => !p); poke(); break;
      case 'stop': exit(); break;
      case 'rewind': seekBy(-STEP * 3); break;
      case 'fastForward': seekBy(STEP * 3); break;
      case 'left': case 'right':
        if (!controls || seekFocused) seekBy(e.eventType === 'left' ? -STEP : STEP);
        else poke();
        break;
      case 'up': case 'down': case 'select': poke(); break;
    }
  });

  const subtitleSelection = subtitle === 'system' ? {type: 'system'} : subtitle === 'off' ? {type: 'disabled'}
    : {type: 'index', value: Number(subtitle.slice(6))};

  return (
    <View style={styles.screen}>
      {!error ? (
        <Video
          key={attempt}
          ref={video}
          style={StyleSheet.absoluteFill}
          source={{uri: title.uri}}
          paused={paused}
          resizeMode="contain"
          loadTimeout={30000}
          textTracks={title.textTracks}
          selectedTextTrack={subtitleSelection}
          subtitleStyle={{fontSize: 44, paddingBottom: controls ? 260 : 70}}
          onTextTracks={e => setTracks(e.textTracks)}
          onLoad={e => {
            setLoaded(true);
            setBuffering(false);
            setDuration(e.duration);
            pos.current.duration = e.duration;
            if (startAt > 0 && !live) video.current?.seek(startAt);
          }}
          onProgress={e => {
            pos.current.current = e.currentTime;
            if (e.duration) pos.current.duration = e.duration;
            setCurrent(e.currentTime);
            if (e.duration && e.duration !== duration) setDuration(e.duration);
          }}
          onBuffer={e => setBuffering(e.isBuffering)}
          onEnd={() => { if (!live) saveProgress(id, 0, pos.current.duration); onExit(id); }}
          onError={e => setError(e?.error?.errorText || e?.error?.errorCode || 'The video could not be played.')}
        />
      ) : null}

      {(buffering || !loaded) && !error ? (
        <View style={styles.center} pointerEvents="none">
          <ActivityIndicator size={84} color="#ffffff" />
          {!loaded ? <Text style={styles.loadingText}>Loading {title.title}…</Text> : null}
        </View>
      ) : null}

      {error ? (
        <View style={styles.center}>
          <View style={styles.errorCard}>
            <Text style={styles.errorTitle}>Can't play this right now</Text>
            <Text style={styles.errorText}>{String(error)}</Text>
            <View style={{flexDirection: 'row', marginTop: 34}}>
              <Button primary preferred label="Try again" onPress={() => { setError(null); setLoaded(false); setBuffering(true); setAttempt(a => a + 1); }} />
              <Button label="Back" onPress={exit} />
            </View>
          </View>
        </View>
      ) : null}

      {controls && !error ? (
        <Animated.View style={[StyleSheet.absoluteFill, {opacity: fade}]}>
          <View style={styles.topScrim}>
            <Text style={styles.kicker}>{title.kicker.toUpperCase()}</Text>
            <Text style={styles.playerTitle}>{title.title}</Text>
          </View>
          <View style={styles.bottomScrim}>
            {live ? (
              <View style={styles.liveRow}>
                <View style={styles.liveBadge}><View style={styles.liveDot} /><Text style={styles.liveText}>LIVE</Text></View>
              </View>
            ) : (
              <>
                <SeekBar current={current} duration={duration} target={seekTarget} onFocusChange={setSeekFocused} />
                <View style={styles.times}>
                  <Text style={styles.time}>{formatTime(seekTarget ?? current)}</Text>
                  <Text style={styles.time}>−{formatTime(Math.max(0, duration - (seekTarget ?? current)))}</Text>
                </View>
              </>
            )}
            <View style={styles.controlsRow}>
              <View style={{width: 200}} />
              <View style={styles.transport}>
                {!live ? <RoundButton icon={p => <SkipIcon {...p} back />} onPress={() => seekBy(-STEP)} /> : null}
                <RoundButton big preferred icon={paused ? PlayIcon : PauseIcon} onPress={() => { setPaused(p => !p); poke(); }} />
                {!live ? <RoundButton icon={SkipIcon} onPress={() => seekBy(STEP)} /> : null}
              </View>
              <View style={{width: 200, alignItems: 'flex-end'}}>
                <RoundButton icon={CCIcon} onPress={() => setMenu(true)} />
              </View>
            </View>
          </View>
        </Animated.View>
      ) : null}

      <SubtitleMenu visible={menu} tracks={tracks} selected={subtitle} onSelect={setSubtitle} onClose={() => { setMenu(false); poke(); }} />
    </View>
  );
}

const PAD = 96;
const styles = StyleSheet.create({
  screen: {flex: 1, backgroundColor: '#000'},
  center: {...FILL, alignItems: 'center', justifyContent: 'center'},
  loadingText: {color: C.dim, fontSize: 28, marginTop: 28, fontWeight: '600'},
  errorCard: {width: 880, padding: 56, borderRadius: 24, backgroundColor: 'rgba(21,27,38,0.96)', alignItems: 'flex-start',
              boxShadow: '0 30px 80px rgba(0,0,0,0.6)'},
  errorTitle: {color: C.text, fontSize: 40, fontWeight: '800'},
  errorText: {color: C.dim, fontSize: 26, marginTop: 14, lineHeight: 36},
  topScrim: {position: 'absolute', left: 0, right: 0, top: 0, height: 260, paddingTop: 64, paddingLeft: PAD,
             experimental_backgroundImage: 'linear-gradient(to bottom, rgba(0,0,0,0.85), rgba(0,0,0,0))'},
  kicker: {color: C.accent, fontSize: 20, fontWeight: '800', letterSpacing: 3},
  playerTitle: {color: C.text, fontSize: 52, fontWeight: '800', marginTop: 6},
  bottomScrim: {position: 'absolute', left: 0, right: 0, bottom: 0, height: 380, paddingHorizontal: PAD, justifyContent: 'flex-end',
                paddingBottom: 56,
                experimental_backgroundImage: 'linear-gradient(to bottom, rgba(0,0,0,0), rgba(0,0,0,0.88) 55%)'},
  seekHit: {height: 44, justifyContent: 'center'},
  seekTrack: {height: 8, borderRadius: 4, backgroundColor: 'rgba(255,255,255,0.28)', overflow: 'hidden'},
  seekTrackFocused: {height: 12, borderRadius: 6},
  seekFill: {height: '100%', backgroundColor: C.accent},
  seekKnob: {position: 'absolute', width: 22, height: 22, marginLeft: -11, borderRadius: 11, backgroundColor: '#fff', opacity: 0},
  seekKnobFocused: {opacity: 1, width: 32, height: 32, marginLeft: -16, borderRadius: 16, boxShadow: '0 0 18px 4px rgba(255,106,61,0.7)'},
  seekBubble: {position: 'absolute', bottom: 46, width: 140, marginLeft: -70, alignItems: 'center'},
  seekBubbleText: {color: '#0b0f17', backgroundColor: '#fff', fontSize: 26, fontWeight: '800', paddingHorizontal: 14,
                   paddingVertical: 6, borderRadius: 8, overflow: 'hidden'},
  times: {flexDirection: 'row', justifyContent: 'space-between', marginTop: 6},
  time: {color: C.dim, fontSize: 24, fontWeight: '600'},
  controlsRow: {flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', marginTop: 22},
  transport: {flexDirection: 'row', alignItems: 'center'},
  liveRow: {flexDirection: 'row', marginBottom: 10},
  liveBadge: {flexDirection: 'row', alignItems: 'center', backgroundColor: C.live, borderRadius: 8, paddingHorizontal: 16, height: 42},
  liveDot: {width: 12, height: 12, borderRadius: 6, backgroundColor: '#fff', marginRight: 10},
  liveText: {color: '#fff', fontSize: 22, fontWeight: '800', letterSpacing: 2},
  menuBackdrop: {flex: 1, flexDirection: 'row', justifyContent: 'flex-end', backgroundColor: 'rgba(0,0,0,0.35)'},
  menu: {width: 620, height: '100%', backgroundColor: 'rgba(17,22,32,0.97)', paddingTop: 80, paddingHorizontal: 48,
         boxShadow: '-20px 0 60px rgba(0,0,0,0.5)'},
  menuTitle: {color: C.text, fontSize: 40, fontWeight: '800', marginBottom: 30},
  menuItem: {flexDirection: 'row', alignItems: 'center', height: 76, borderRadius: 14, paddingHorizontal: 22, marginBottom: 8},
  menuItemFocused: {backgroundColor: '#fff'},
  radio: {width: 30, height: 30, borderRadius: 15, borderWidth: 3, borderColor: C.dim, alignItems: 'center', justifyContent: 'center',
          marginRight: 22},
  radioOn: {borderColor: C.accent},
  radioDot: {width: 14, height: 14, borderRadius: 7, backgroundColor: C.accent},
  menuLabel: {color: C.text, fontSize: 28, fontWeight: '600', flex: 1},
  menuSub: {color: C.faint, fontSize: 22, fontWeight: '600'},
});
