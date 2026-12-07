// Theme and small building blocks: icons drawn with views (no icon font needed), buttons and cards
// that show remote focus, and a clock.
import React, {useEffect, useRef, useState} from 'react';
import {Animated, Image, Pressable, StyleSheet, Text, View} from 'react-native';

export const C = {
  bg: '#0b0f17',
  surface: '#151b26',
  surface2: '#1f2735',
  text: '#f2f5fa',
  dim: '#a9b3c4',
  faint: '#6b7587',
  accent: '#ff6a3d',
  accent2: '#7c3aed',
  live: '#e5263b',
  focus: '#ffffff',
};

// ---- icons ----

// StyleSheet.absoluteFillObject is gone from React Native 0.88
export const FILL = {position: 'absolute', left: 0, right: 0, top: 0, bottom: 0};

export function PlayIcon({size = 28, color = C.text}) {
  // a right-pointing triangle from thin rows, widest in the middle
  const rows = Math.max(6, Math.round(size / 2));
  const h = (size * 0.84) / rows, w = size * 0.76;
  return (
    <View style={{width: size, height: size, justifyContent: 'center', paddingLeft: size * 0.16}}>
      {Array.from({length: rows}, (_, i) => {
        const f = 1 - Math.abs((i + 0.5) / rows * 2 - 1);
        return <View key={i} style={{width: Math.max(1, w * f), height: h, backgroundColor: color}} />;
      })}
    </View>
  );
}

export function PauseIcon({size = 28, color = C.text}) {
  const bar = {width: size * 0.26, height: size * 0.8, borderRadius: size * 0.06, backgroundColor: color};
  return (
    <View style={{width: size, height: size, flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: size * 0.18}}>
      <View style={bar} />
      <View style={bar} />
    </View>
  );
}

export function SkipIcon({size = 28, color = C.text, seconds = 10, back = false}) {
  return (
    <View style={{width: size * 1.3, height: size, alignItems: 'center', justifyContent: 'center'}}>
      <Text style={{color, fontSize: size * 0.62, fontWeight: '800', letterSpacing: -0.5}}>{back ? '−' : '+'}{seconds}</Text>
    </View>
  );
}

export function CCIcon({size = 28, color = C.text}) {
  return (
    <View style={{width: size * 1.3, height: size * 0.86, borderWidth: 2.5, borderColor: color, borderRadius: size * 0.16,
                  alignItems: 'center', justifyContent: 'center'}}>
      <Text style={{color, fontSize: size * 0.42, fontWeight: '800'}}>CC</Text>
    </View>
  );
}

// ---- focusable things ----

export function useFocusState() {
  const [focused, setFocused] = useState(false);
  return [focused, {onFocus: () => setFocused(true), onBlur: () => setFocused(false)}];
}

// A pill button: the focused one turns white with dark content
export function Button({label, icon: Icon, onPress, preferred, primary, compact, onFocus}) {
  const [focused, handlers] = useFocusState();
  const fg = focused ? '#0b0f17' : C.text;
  return (
    <Pressable
      hasTVPreferredFocus={preferred}
      onPress={onPress}
      onFocus={() => { handlers.onFocus(); onFocus?.(); }}
      onBlur={handlers.onBlur}
      style={[styles.button, compact && styles.buttonCompact, primary && !focused && styles.buttonPrimary,
              focused && styles.buttonFocused]}>
      {Icon ? <Icon size={compact ? 26 : 24} color={fg} /> : null}
      {label ? <Text style={[styles.buttonText, {color: fg}, Icon && {marginLeft: 12}]}>{label}</Text> : null}
    </Pressable>
  );
}

// A round icon button for the player's controls
export function RoundButton({icon: Icon, onPress, preferred, big, onFocus, onBlur}) {
  const [focused, handlers] = useFocusState();
  const size = big ? 96 : 76;
  return (
    <Pressable
      hasTVPreferredFocus={preferred}
      onPress={onPress}
      onFocus={() => { handlers.onFocus(); onFocus?.(); }}
      onBlur={() => { handlers.onBlur(); onBlur?.(); }}
      style={[styles.round, {width: size, height: size, borderRadius: size / 2}, focused && styles.roundFocused]}>
      <Icon size={big ? 38 : 30} color={focused ? '#0b0f17' : C.text} />
    </Pressable>
  );
}

// A 16:9 poster card: grows and glows when focused; a progress bar when partly watched
export const CARD_W = 384;
export const CARD_H = 216;

export function Card({title, image, progress, live, onPress, onFocus, preferred}) {
  const [focused, handlers] = useFocusState();
  const scale = useRef(new Animated.Value(1)).current;
  useEffect(() => {
    Animated.spring(scale, {toValue: focused ? 1.08 : 1, useNativeDriver: true, speed: 22, bounciness: 4}).start();
  }, [focused, scale]);
  return (
    <Pressable hasTVPreferredFocus={preferred} onPress={onPress}
               onFocus={() => { handlers.onFocus(); onFocus?.(); }} onBlur={handlers.onBlur}
               style={styles.cardSlot}>
      <Animated.View style={[styles.card, focused && styles.cardFocused, {transform: [{scale}]}]}>
        <Image source={image} style={styles.cardImage} />
        <View style={styles.cardShade} />
        <Text numberOfLines={1} style={styles.cardTitle}>{title}</Text>
        {live ? <View style={styles.liveBadge}><View style={styles.liveDot} /><Text style={styles.liveText}>LIVE</Text></View> : null}
        {progress > 0 ? (
          <View style={styles.cardProgressTrack}>
            <View style={[styles.cardProgress, {width: `${Math.round(Math.min(1, progress) * 100)}%`}]} />
          </View>
        ) : null}
      </Animated.View>
    </Pressable>
  );
}

export function Clock({style}) {
  const [now, setNow] = useState(() => new Date());
  useEffect(() => {
    const t = setInterval(() => setNow(new Date()), 10000);
    return () => clearInterval(t);
  }, []);
  const hh = now.getHours(), mm = String(now.getMinutes()).padStart(2, '0');
  return <Text style={style}>{`${((hh + 11) % 12) + 1}:${mm} ${hh < 12 ? 'AM' : 'PM'}`}</Text>;
}

export function formatTime(seconds) {
  if (!isFinite(seconds) || seconds < 0) seconds = 0;
  const s = Math.floor(seconds % 60), m = Math.floor(seconds / 60) % 60, h = Math.floor(seconds / 3600);
  const two = n => String(n).padStart(2, '0');
  return h > 0 ? `${h}:${two(m)}:${two(s)}` : `${m}:${two(s)}`;
}

const styles = StyleSheet.create({
  button: {flexDirection: 'row', alignItems: 'center', height: 64, paddingHorizontal: 34, borderRadius: 32,
           backgroundColor: 'rgba(255,255,255,0.14)', marginRight: 20},
  buttonCompact: {paddingHorizontal: 26},
  buttonPrimary: {backgroundColor: C.accent},
  buttonFocused: {backgroundColor: C.focus, boxShadow: '0 0 28px 2px rgba(255,255,255,0.35)'},
  buttonText: {fontSize: 26, fontWeight: '700'},
  round: {alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(255,255,255,0.16)', marginHorizontal: 14},
  roundFocused: {backgroundColor: C.focus, boxShadow: '0 0 30px 4px rgba(255,255,255,0.35)'},
  cardSlot: {width: CARD_W, height: CARD_H, marginRight: 32},
  card: {width: CARD_W, height: CARD_H, borderRadius: 14, overflow: 'hidden', backgroundColor: C.surface,
         borderWidth: 3, borderColor: 'transparent'},
  cardFocused: {borderColor: C.focus, boxShadow: '0 18px 40px rgba(0,0,0,0.6)'},
  cardImage: {position: 'absolute', left: 0, top: 0, width: CARD_W - 6, height: CARD_H - 6},
  cardShade: {position: 'absolute', left: 0, right: 0, bottom: 0, height: 110,
              experimental_backgroundImage: 'linear-gradient(to bottom, rgba(0,0,0,0), rgba(0,0,0,0.85))'},
  cardTitle: {position: 'absolute', left: 18, right: 18, bottom: 16, color: C.text, fontSize: 24, fontWeight: '700'},
  liveBadge: {position: 'absolute', left: 14, top: 14, flexDirection: 'row', alignItems: 'center', backgroundColor: C.live,
              borderRadius: 6, paddingHorizontal: 10, height: 30},
  liveDot: {width: 9, height: 9, borderRadius: 5, backgroundColor: '#fff', marginRight: 7},
  liveText: {color: '#fff', fontSize: 17, fontWeight: '800', letterSpacing: 1},
  cardProgressTrack: {position: 'absolute', left: 0, right: 0, bottom: 0, height: 6, backgroundColor: 'rgba(255,255,255,0.25)'},
  cardProgress: {height: 6, backgroundColor: C.accent},
});
