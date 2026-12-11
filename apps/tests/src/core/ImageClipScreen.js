// Images in plain boxes and in rounded clipping boxes (overflow: hidden with a radius), from HTTPS
// and from a data: URI. Each logs its load or error, so a TV that shows a blank tile tells why.
import React from 'react';
import {ActivityIndicator, Image, StyleSheet, Text, View} from 'react-native';

const JPG = 'https://upload.wikimedia.org/wikipedia/commons/c/c5/Big_buck_bunny_poster_big.jpg';
const PNG = 'https://peach.blender.org/wp-content/uploads/bbb-splash.png';
// a 2x2 red, green, blue, white PNG
const DATA = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAFElEQVR4nGP4z8Dwn+EEEANpMAAARzQJwPrB2vgAAAAASUVORK5CYII=';
// as React Fin asks for them, from Jellyfin's public demo server (images need no sign-in)
const JELLYFIN = [
  ['jellyfin card', 'https://demo.jellyfin.org/stable/Items/c002f0f88ee970cce7f138bbc925de64/Images/Primary?fillWidth=220&fillHeight=330&quality=90&tag=50267d2518c172701a0c3e2f80a10a33&format=Jpg'],
  ['jellyfin card 2', 'https://demo.jellyfin.org/stable/Items/a8f85ca6627e583fdc47846d0376c36f/Images/Primary?fillWidth=220&fillHeight=330&quality=90&tag=bc4cc60d1894475ddbaa614dcf765b13&format=Jpg'],
  ['jellyfin backdrop', 'https://demo.jellyfin.org/stable/Items/c002f0f88ee970cce7f138bbc925de64/Images/Backdrop?fillWidth=1920&fillHeight=1080&quality=80&tag=545281894daf67361d92ae7e13c80d68&format=Jpg'],
  ['jellyfin logo', 'https://demo.jellyfin.org/stable/Items/c002f0f88ee970cce7f138bbc925de64/Images/Logo?fillHeight=150&quality=90&tag=7b8e65b5b145c8798e05ac7cc6876ddc&format=Png'],
];
const SOURCES = [...JELLYFIN, ['https jpg', JPG], ['data png', DATA]];
const BOXES = [['plain', {}], ['radius, no clip', {borderRadius: 24}], ['radius + clip', {borderRadius: 24, overflow: 'hidden'}],
  ['round + clip', {borderRadius: 90, overflow: 'hidden'}], ['clip, no radius', {overflow: 'hidden'}]];

const log = (what, ...rest) => console.log('[imageclip]', what, ...rest);

export default function ImageClipScreen() {
  return (
    <View style={s.page}>
      <Text style={s.title}>Images in rounded clips</Text>
      <ActivityIndicator style={s.spinner} size="large" color="#fff" />{/* repaints every frame, as moving focus does */}
      {SOURCES.map(([name, uri]) => (
        <View key={name} style={s.row}>
          <Text style={s.label}>{name}</Text>
          {BOXES.map(([box, style]) => (
            <View key={box} style={s.cell}>
              <View style={[s.frame, style]}>
                <Image source={{uri}} style={s.image} resizeMode="cover"
                  onLoad={e => log('load', name, box, JSON.stringify(e.nativeEvent?.source ?? {}))}
                  onError={e => log('error', name, box, JSON.stringify(e.nativeEvent ?? {}))} />
              </View>
              <Text style={s.caption}>{box}</Text>
            </View>
          ))}
        </View>
      ))}
    </View>
  );
}

const s = StyleSheet.create({
  page: {flex: 1, backgroundColor: '#111', padding: 40},
  title: {color: '#fff', fontSize: 34, marginBottom: 20},
  spinner: {position: 'absolute', right: 80, top: 40},
  row: {flexDirection: 'row', alignItems: 'center', marginBottom: 12},
  label: {color: '#ccc', fontSize: 22, width: 230},
  cell: {marginRight: 30, alignItems: 'center'},
  frame: {width: 130, height: 130, backgroundColor: '#2a4fd8'},
  image: {width: 130, height: 130},
  caption: {color: '#aaa', fontSize: 18, marginTop: 6},
});
