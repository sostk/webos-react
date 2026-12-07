// {"test":"scroll-focus"}: focus in rows that scroll, every focus logged as 'scrollfocus <row>,<col>'.
// {"still": true}: focusing redraws nothing, so React mounts nothing between presses. Focus must
// still go by where the cards are now, however fast the presses come. From 0,0, right x8 scrolls the
// first row; expected then:  down 1,4  up 0,8  (the cards nearest on screen, not in the content).
// At a row's ends, left and right stay: from 1,0 not to the first row's cards scrolled out on the
// left, from 1,13 not to another row's that show further right.
import React, {useState} from 'react';
import {Pressable, ScrollView, StyleSheet, Text, View} from 'react-native';

const ROWS = 8, COLS = 14;

function Card({name, preferred, still}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable hasTVPreferredFocus={preferred} onBlur={() => still || setFocused(false)}
      onFocus={() => { console.log(`scrollfocus ${name}`); if (!still) setFocused(true); }}
      style={[styles.card, focused && styles.focused]}>
      <Text style={styles.label}>{name}</Text>
    </Pressable>
  );
}

export default function ScrollFocusScreen({launchParams}) {
  return (
    <View style={styles.root}>
      <ScrollView contentContainerStyle={styles.rows}>
        {Array.from({length: ROWS}, (_, r) => (
          <ScrollView key={r} horizontal style={styles.row} contentContainerStyle={styles.cards}>
            {Array.from({length: COLS}, (__, c) => <Card key={c} name={`${r},${c}`} preferred={r + c === 0} still={!!launchParams?.still} />)}
          </ScrollView>
        ))}
      </ScrollView>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#101820'},
  rows: {paddingVertical: 60},
  row: {height: 220, flexGrow: 0},
  cards: {paddingHorizontal: 96},
  card: {width: 300, height: 180, marginRight: 20, borderRadius: 14, backgroundColor: '#22303f', alignItems: 'center', justifyContent: 'center'},
  focused: {backgroundColor: '#4fc3f7'},
  label: {color: '#fff', fontSize: 36},
});
