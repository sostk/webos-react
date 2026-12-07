// Details: the movie, Play / Resume, and a My List toggle (MMKV).
import React from 'react';
import {Image, StyleSheet, Text, View} from 'react-native';
import LinearGradient from 'react-native-linear-gradient';
import {videoById} from '../catalog';
import {useMyList, useProgress} from '../store';
import {FocusButton, colors} from '../ui';

const clock = s => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;

export default function Details({navigation, route}) {
  const video = videoById(route.params.id);
  const [myList, toggle] = useMyList();
  const p = useProgress()[video.id];
  const listed = myList.includes(video.id);
  return (
    <View style={styles.root}>
      <Image source={{uri: video.backdrop}} style={StyleSheet.absoluteFill} resizeMode="cover" />
      <LinearGradient start={{x: 0, y: 0}} end={{x: 1, y: 0}} colors={[colors.bg, 'rgba(11,15,20,0.85)', 'rgba(11,15,20,0.1)']} style={StyleSheet.absoluteFill} />
      <View style={styles.body}>
        <Text style={styles.title}>{video.title}</Text>
        <Text style={styles.meta}>{video.year} · {video.minutes} min · {video.kind}</Text>
        <Text style={styles.text}>{video.description}</Text>
        <View style={styles.buttons}>
          {p ? <FocusButton preferred icon="▶" title={`Resume ${clock(p.position)}`} onPress={() => navigation.navigate('Player', {id: video.id, from: p.position})} /> : null}
          <FocusButton preferred={!p} icon={p ? '↺' : '▶'} title={p ? 'From the start' : 'Play'} onPress={() => navigation.navigate('Player', {id: video.id, from: 0})} />
          <FocusButton icon={listed ? '✓' : '+'} title={listed ? 'In My List' : 'My List'} onPress={() => toggle(video.id)} />
        </View>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: colors.bg},
  body: {paddingHorizontal: 96, paddingTop: 220, width: 1100},
  title: {color: colors.text, fontSize: 72, fontWeight: '700'},
  meta: {color: colors.dim, fontSize: 28, marginTop: 8},
  text: {color: colors.text, fontSize: 30, lineHeight: 44, marginTop: 28},
  buttons: {flexDirection: 'row', marginTop: 48},
});
