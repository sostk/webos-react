import React, {useEffect, useState} from 'react';
import {View, Text, StyleSheet} from 'react-native';

const TILES = [
  {color: '#e63946', title: 'Movies'},
  {color: '#f4a261', title: 'Series'},
  {color: '#2a9d8f', title: 'Live TV'},
  {color: '#457b9d', title: 'Music'},
  {color: '#8338ec', title: 'Games'},
  {color: '#ffbe0b', title: 'Settings'},
];

export default function App() {
  const [tick, setTick] = useState(0);
  useEffect(() => {
    console.log('Hello from React Native on webOS!');
    const id = setInterval(() => setTick(t => t + 1), 1000);
    return () => clearInterval(id);
  }, []);
  return (
    <View style={styles.root}>
      <Text style={styles.title}>React Native on LG webOS</Text>
      <Text style={styles.subtitle}>
        Native Fabric renderer · Hermes · GLES2 — uptime <Text style={styles.accent}>{tick}s</Text>
      </Text>
      <View style={styles.grid}>
        {TILES.map((t, i) => (
          <View key={t.title} style={[styles.tile, {backgroundColor: TILES[(i + tick) % TILES.length].color}]}>
            <Text style={styles.tileTitle}>{t.title}</Text>
            <Text style={styles.tileBody} numberOfLines={2}>
              A longer description that wraps onto a second line and is then truncated with an ellipsis at the end.
            </Text>
          </View>
        ))}
      </View>
      <Text style={styles.footer}>
        Weights: <Text style={{fontWeight: '300'}}>Light</Text> · Regular ·{' '}
        <Text style={{fontWeight: '600'}}>SemiBold</Text> · <Text style={{fontWeight: 'bold'}}>Bold</Text> ·{' '}
        <Text style={{fontStyle: 'italic'}}>Italic</Text> · नमस्ते · こんにちは · Ünïcödé
      </Text>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#101820', padding: 80, alignItems: 'center'},
  title: {color: '#ffffff', fontSize: 64, fontWeight: 'bold'},
  subtitle: {color: '#9fb3c8', fontSize: 28, marginTop: 8},
  accent: {color: '#61dafb', fontWeight: '600'},
  grid: {flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', marginTop: 48, width: 1500},
  tile: {width: 440, height: 240, margin: 20, borderRadius: 24, padding: 28, justifyContent: 'flex-end',
         borderWidth: 3, borderColor: 'rgba(255,255,255,0.35)'},
  tileTitle: {color: '#ffffff', fontSize: 40, fontWeight: 'bold'},
  tileBody: {color: 'rgba(255,255,255,0.85)', fontSize: 22, marginTop: 6},
  footer: {color: '#cfd8e3', fontSize: 26, marginTop: 40},
});
