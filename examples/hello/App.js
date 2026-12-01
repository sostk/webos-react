import React, {useEffect, useState} from 'react';
import {View, StyleSheet} from 'react-native';

const COLORS = ['#e63946', '#f4a261', '#2a9d8f', '#457b9d', '#8338ec', '#ffbe0b'];

export default function App() {
  const [tick, setTick] = useState(0);
  useEffect(() => {
    console.log('Hello from React Native on webOS!');
    const id = setInterval(() => setTick(t => t + 1), 1000);
    return () => clearInterval(id);
  }, []);
  useEffect(() => { if (tick) console.log('tick', tick); }, [tick]);
  return (
    <View style={styles.root}>
      {COLORS.map((c, i) => (
        <View key={c} style={[styles.tile, {backgroundColor: COLORS[(i + tick) % COLORS.length]}]} />
      ))}
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#101820', flexDirection: 'row', flexWrap: 'wrap',
         alignContent: 'center', justifyContent: 'center', padding: 40},
  tile: {width: 400, height: 300, margin: 20, borderRadius: 24},
});
