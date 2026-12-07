// Focusable building blocks for the remote: a button and a poster card that grow when focused.
import React, {useState} from 'react';
import {Image, Pressable, StyleSheet, Text, View} from 'react-native';

export const colors = {bg: '#0b0f14', panel: '#151c25', text: '#f2f5f8', dim: '#93a1b0', accent: '#ffb020'};

export function FocusButton({title, icon, onPress, preferred, style, onFocus}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable hasTVPreferredFocus={preferred} onPress={onPress}
      onFocus={() => { setFocused(true); onFocus?.(); }} onBlur={() => setFocused(false)}
      style={[styles.button, focused && styles.buttonFocused, style]}>
      <Text style={[styles.buttonText, focused && styles.buttonTextFocused]}>{icon ? `${icon}  ` : ''}{title}</Text>
    </Pressable>
  );
}

export function Card({image, title, subtitle, progress, onPress, onFocus, preferred, width = 384, height = 216}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable hasTVPreferredFocus={preferred} onPress={onPress}
      onFocus={() => { setFocused(true); onFocus?.(); }} onBlur={() => setFocused(false)}
      style={[styles.card, {width}, focused && styles.cardFocused]}>
      <View style={[styles.cardImageBox, {width, height}, focused && styles.cardImageFocused]}>
        <Image source={{uri: image}} style={{width, height}} resizeMode="cover" />
        {progress > 0 && (
          <View style={styles.progressTrack}><View style={[styles.progressFill, {width: `${Math.min(100, progress * 100)}%`}]} /></View>
        )}
      </View>
      <Text numberOfLines={1} style={[styles.cardTitle, focused && {color: colors.accent}]}>{title}</Text>
      {subtitle ? <Text numberOfLines={1} style={styles.cardSubtitle}>{subtitle}</Text> : null}
    </Pressable>
  );
}

const styles = StyleSheet.create({
  button: {paddingHorizontal: 36, paddingVertical: 16, borderRadius: 12, backgroundColor: 'rgba(255,255,255,0.12)', marginRight: 20},
  buttonFocused: {backgroundColor: colors.text, transform: [{scale: 1.06}]},
  buttonText: {color: colors.text, fontSize: 28, fontWeight: '600'},
  buttonTextFocused: {color: colors.bg},
  card: {marginRight: 28},
  cardFocused: {transform: [{scale: 1.06}]},
  cardImageBox: {borderRadius: 12, overflow: 'hidden', backgroundColor: colors.panel, borderWidth: 4, borderColor: 'transparent'},
  cardImageFocused: {borderColor: colors.accent, boxShadow: '0 8px 24px rgba(0,0,0,0.6)'},
  progressTrack: {position: 'absolute', left: 12, right: 12, bottom: 10, height: 6, borderRadius: 3, backgroundColor: 'rgba(255,255,255,0.3)'},
  progressFill: {height: 6, borderRadius: 3, backgroundColor: colors.accent},
  cardTitle: {color: colors.text, fontSize: 24, fontWeight: '600', marginTop: 10},
  cardSubtitle: {color: colors.dim, fontSize: 20, marginTop: 2},
});
