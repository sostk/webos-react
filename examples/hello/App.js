import React, {useEffect, useState} from 'react';
import {View, Text, Pressable, BackHandler, StyleSheet} from 'react-native';

const TILES = [
  {color: '#e63946', title: 'Movies'},
  {color: '#f4a261', title: 'Series'},
  {color: '#2a9d8f', title: 'Live TV'},
  {color: '#457b9d', title: 'Music'},
  {color: '#8338ec', title: 'Games'},
  {color: '#d4a20b', title: 'Settings'},
];

function Tile({tile, preferred, onSelect}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable
      hasTVPreferredFocus={preferred}
      onFocus={() => setFocused(true)}
      onBlur={() => setFocused(false)}
      onPress={() => onSelect(tile.title)}
      style={[styles.tile, {backgroundColor: tile.color}, focused && styles.tileFocused]}>
      <Text style={styles.tileTitle}>{tile.title}</Text>
      <Text style={styles.tileBody} numberOfLines={2}>
        A longer description that wraps onto a second line and is then truncated with an ellipsis at the end.
      </Text>
    </Pressable>
  );
}

export default function App() {
  const [selected, setSelected] = useState(null);
  const [backs, setBacks] = useState(0);
  const [movies, setMovies] = useState('loading…');
  useEffect(() => {
    fetch('https://reactnative.dev/movies.json')
      .then(r => r.json())
      .then(j => setMovies(j.movies.map(m => `${m.title} (${m.releaseYear})`).join(' · ')))
      .catch(e => setMovies('fetch failed: ' + e.message));
  }, []);
  useEffect(() => {
    console.log('Hello from React Native on webOS!');
    const sub = BackHandler.addEventListener('hardwareBackPress', () => {
      setBacks(b => b + 1);
      console.log('back pressed');
      return backs < 1; // first BACK is handled by the app; the second leaves it
    });
    return () => sub.remove();
  }, [backs]);
  return (
    <View style={styles.root}>
      <Text style={styles.title}>React Native on LG webOS</Text>
      <Text style={styles.subtitle}>
        Use the remote: arrows move focus, OK selects, BACK twice exits.
      </Text>
      <View style={styles.grid}>
        {TILES.map((t, i) => (
          <Tile key={t.title} tile={t} preferred={i === 0} onSelect={title => { setSelected(title); console.log('selected', title); }} />
        ))}
      </View>
      <Text style={styles.footer}>
        Selected: <Text style={styles.accent}>{selected ?? '—'}</Text>   ·   BACK presses: {backs}
      </Text>
      <Text style={styles.net} numberOfLines={1}>fetch(): {movies}</Text>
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
         borderWidth: 4, borderColor: 'transparent', opacity: 0.8},
  tileFocused: {borderColor: '#ffffff', opacity: 1, transform: [{scale: 1.08}]},
  tileTitle: {color: '#ffffff', fontSize: 40, fontWeight: 'bold'},
  tileBody: {color: 'rgba(255,255,255,0.85)', fontSize: 22, marginTop: 6},
  footer: {color: '#cfd8e3', fontSize: 30, marginTop: 40},
  net: {color: '#8ab4f8', fontSize: 24, marginTop: 16, maxWidth: 1600},
});
