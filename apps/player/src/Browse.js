// The home screen: the focused title's artwork fills the screen behind its name, details and
// buttons; rows of cards below (Continue watching first). Focusing a card shows that title.
import React, {useEffect, useMemo, useRef, useState} from 'react';
import {Animated, Image, ScrollView, StyleSheet, Text, View} from 'react-native';
import NetInfo from '@react-native-community/netinfo';
import {ROWS, TITLES, byId, metaLine} from './catalog';
import {useProgress} from './progress';
import {Button, C, Card, Clock, FILL, PlayIcon, formatTime} from './ui';

function Backdrop({title}) {
  // the new artwork fades in over the last one
  const [layers, setLayers] = useState([{key: title.id, title, opacity: new Animated.Value(1)}]);
  useEffect(() => {
    setLayers(prev => {
      if (prev[prev.length - 1].key === title.id) return prev;
      const opacity = new Animated.Value(0);
      Animated.timing(opacity, {toValue: 1, duration: 450, useNativeDriver: true}).start();
      return [...prev.slice(-1), {key: title.id, title, opacity}];
    });
  }, [title]);
  return (
    <View style={StyleSheet.absoluteFill}>
      {layers.map(l => (
        <Animated.View key={l.key} style={[StyleSheet.absoluteFill, {opacity: l.opacity}]}>
          <Image source={l.title.backdrop ?? l.title.card} style={styles.backdropImage} />
        </Animated.View>
      ))}
      <View style={styles.scrimLeft} />
      <View style={styles.scrimBottom} />
    </View>
  );
}

function Badge({label}) {
  const live = label === 'LIVE';
  return (
    <View style={[styles.badge, live && {backgroundColor: C.live, borderColor: C.live}]}>
      <Text style={styles.badgeText}>{label}</Text>
    </View>
  );
}

function useOnline() {
  const [online, setOnline] = useState(true);
  useEffect(() => NetInfo.addEventListener(s => setOnline(s.isConnected !== false && s.isInternetReachable !== false)), []);
  return online;
}

export default function Browse({onPlay, focusId}) {
  const progress = useProgress();
  const online = useOnline();
  const [heroId, setHeroId] = useState(focusId ?? TITLES[0].id);
  const hero = byId[heroId];
  const heroProgress = progress[heroId];

  const rows = useMemo(() => {
    const continuing = Object.entries(progress)
      .filter(([id]) => byId[id])
      .sort((a, b) => b[1].at - a[1].at)
      .map(([id]) => id);
    return continuing.length ? [{title: 'Continue watching', ids: continuing}, ...ROWS] : ROWS;
  }, [progress]);

  // the card to focus when coming back from the player: its first appearance
  const preferredKey = useRef(null);
  if (preferredKey.current === null && focusId) {
    const row = rows.findIndex(r => r.ids.includes(focusId));
    preferredKey.current = row >= 0 ? `${row}:${focusId}` : '';
  }

  return (
    <View style={styles.screen}>
      <Backdrop title={hero} />
      <View style={styles.header}>
        <View style={styles.logo}>
          <View style={styles.logoMark}><PlayIcon size={22} color="#fff" /></View>
          <Text style={styles.logoText}>OPEN <Text style={{fontWeight: '300'}}>CINEMA</Text></Text>
        </View>
        {!online ? <Text style={styles.offline}>No internet connection</Text> : null}
        <Clock style={styles.clock} />
      </View>
      <View style={styles.hero}>
        <Text style={styles.kicker}>{hero.kicker.toUpperCase()}</Text>
        <Text style={styles.title} numberOfLines={1}>{hero.title}</Text>
        <View style={styles.metaRow}>
          <Text style={styles.meta}>{metaLine(hero)}</Text>
          {hero.badges.map(b => <Badge key={b} label={b} />)}
        </View>
        <Text style={styles.description} numberOfLines={3}>{hero.description}</Text>
        <View style={styles.buttons}>
          <Button primary preferred={!focusId} icon={PlayIcon}
                  label={heroProgress ? `Resume  ${formatTime(heroProgress.position)}` : hero.live ? 'Watch live' : 'Play'}
                  onPress={() => onPlay(hero.id, heroProgress?.position ?? 0)} />
          {heroProgress ? <Button label="Start over" onPress={() => onPlay(hero.id, 0)} /> : null}
        </View>
      </View>
      <Text style={styles.credit}>{hero.credit}</Text>
      {/* only the rows scroll, in their own clipped area under the hero */}
      <ScrollView style={styles.rows} contentContainerStyle={{paddingBottom: 260}}>
        {rows.map((row, r) => (
          <View key={row.title} style={styles.row}>
            <Text style={styles.rowTitle}>{row.title}</Text>
            <ScrollView horizontal contentContainerStyle={styles.rowContent}>
              {row.ids.map(id => {
                const t = byId[id];
                const p = progress[id];
                return (
                  <Card key={id} title={t.title} image={t.card} live={t.live}
                        progress={p ? p.position / p.duration : 0}
                        preferred={preferredKey.current === `${r}:${id}`}
                        onFocus={() => setHeroId(id)}
                        onPress={() => onPlay(id, p?.position ?? 0)} />
                );
              })}
            </ScrollView>
          </View>
        ))}
      </ScrollView>
    </View>
  );
}

const PAD = 96;
const styles = StyleSheet.create({
  screen: {flex: 1, backgroundColor: C.bg},
  backdropImage: {position: 'absolute', right: 0, top: 0, width: 1920, height: 1080},
  scrimLeft: {...FILL,
              experimental_backgroundImage: 'linear-gradient(to right, rgba(11,15,23,0.97) 0%, rgba(11,15,23,0.85) 30%, rgba(11,15,23,0.2) 65%, rgba(11,15,23,0) 100%)'},
  scrimBottom: {...FILL,
                experimental_backgroundImage: 'linear-gradient(to bottom, rgba(11,15,23,0) 30%, rgba(11,15,23,0.8) 55%, rgba(11,15,23,1) 68%)'},
  header: {position: 'absolute', left: PAD, right: PAD, top: 48, height: 60, flexDirection: 'row', alignItems: 'center', zIndex: 2},
  logo: {flexDirection: 'row', alignItems: 'center', flex: 1},
  logoMark: {width: 44, height: 44, borderRadius: 12, alignItems: 'center', justifyContent: 'center', marginRight: 16,
             experimental_backgroundImage: 'linear-gradient(135deg, #ff6a3d, #7c3aed)'},
  logoText: {color: C.text, fontSize: 30, fontWeight: '800', letterSpacing: 4},
  offline: {color: '#fff', backgroundColor: C.live, fontSize: 22, fontWeight: '700', paddingHorizontal: 18, paddingVertical: 8,
            borderRadius: 8, marginRight: 32},
  clock: {color: C.dim, fontSize: 28, fontWeight: '600'},
  hero: {position: 'absolute', left: PAD, top: 150, width: 1100},
  kicker: {color: C.accent, fontSize: 22, fontWeight: '800', letterSpacing: 3, marginBottom: 10},
  title: {color: C.text, fontSize: 80, fontWeight: '800', letterSpacing: -1.5},
  metaRow: {flexDirection: 'row', alignItems: 'center', marginTop: 14, marginBottom: 22},
  meta: {color: C.dim, fontSize: 24, fontWeight: '600', marginRight: 18},
  badge: {borderWidth: 2, borderColor: 'rgba(255,255,255,0.45)', borderRadius: 6, paddingHorizontal: 9, height: 32,
          justifyContent: 'center', marginRight: 10},
  badgeText: {color: C.text, fontSize: 17, fontWeight: '800', letterSpacing: 0.5},
  description: {color: '#d3dae6', fontSize: 26, lineHeight: 38, width: 900},
  buttons: {flexDirection: 'row', marginTop: 30},
  credit: {position: 'absolute', right: PAD, top: 588, color: C.dim, fontSize: 19},
  rows: {position: 'absolute', left: 0, right: 0, top: 640, bottom: 0},
  row: {marginBottom: 20},
  rowTitle: {color: C.text, fontSize: 30, fontWeight: '700', marginLeft: PAD, marginBottom: 4},
  rowContent: {paddingLeft: PAD, paddingRight: PAD, paddingVertical: 20},
});
