// A photo at full screen, its author and size.
import React, {useState} from 'react';
import {ActivityIndicator, Image, StyleSheet, Text, View} from 'react-native';
import {colors} from '../ui';

export default function Photo({route}) {
  const {photo} = route.params;
  const [loaded, setLoaded] = useState(false);
  return (
    <View style={styles.root}>
      <Image source={{uri: photo.full}} style={StyleSheet.absoluteFill} resizeMode="contain" onLoad={() => setLoaded(true)} />
      {!loaded && <ActivityIndicator size="large" color={colors.accent} style={styles.spinner} />}
      <View style={styles.caption}>
        <Text style={styles.author}>{photo.author}</Text>
        <Text style={styles.meta}>{photo.width} × {photo.height} · picsum.photos #{photo.id} · BACK to return</Text>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#000'},
  spinner: {position: 'absolute', top: 510, left: 930},
  caption: {position: 'absolute', left: 96, bottom: 64, paddingHorizontal: 28, paddingVertical: 16, borderRadius: 12, backgroundColor: 'rgba(0,0,0,0.6)'},
  author: {color: colors.text, fontSize: 36, fontWeight: '700'},
  meta: {color: colors.dim, fontSize: 22, marginTop: 4},
});
