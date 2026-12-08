// {"screen":"focus"}: TVFocusGuideView and nextFocus* (every focus change is logged as 'focus <name>').
//
//   Top1 Top2
//   [ C1  C2  C3  C4 ]   guide: autoFocus, trapFocusRight
//   B1         [  empty guide: destinations C2  ]
//
// Keys from Top1: down right right up down right right down left down right
// Expected:  C1 (first child) C2 C3 Top2 C3 (autoFocus, not C2 below Top2) C4 C4 (trapped)
//            C2 (empty guide -> destination) C1 B1 Top2 (B1's nextFocusRight, not the guide)
import React, {useEffect, useRef, useState} from 'react';
import {Pressable, StyleSheet, Text, View, findNodeHandle} from 'react-native';
import {TVFocusGuideView} from 'react-native-webos-core';

// Pressable's ({focused}) state: logged as 'styled <name>' when the style sees the focus
const Item = React.forwardRef(function Item({name, style, preferred, ...rest}, ref) {
  return (
    <Pressable ref={ref} hasTVPreferredFocus={preferred} {...rest}
               onFocus={() => console.log('focus', name)}
               style={({focused}) => {
                 focused && console.log('styled', name);
                 return [styles.item, style, focused && styles.focused];
               }}>
      {({focused}) => <Text style={[styles.label, focused && styles.labelFocused]}>{name}</Text>}
    </Pressable>
  );
});

export default function FocusScreen() {
  const c2 = useRef(null);
  const top2 = useRef(null);
  const [top2Tag, setTop2Tag] = useState();
  useEffect(() => setTop2Tag(findNodeHandle(top2.current)), []);
  return (
    <View style={styles.screen}>
      <Text style={styles.title}>TVFocusGuideView / nextFocus*</Text>
      <View style={[styles.row, {top: 140}]}>
        <Item name="Top1" preferred style={{left: 100}} />
        <Item name="Top2" ref={top2} style={{left: 500}} />
      </View>
      <TVFocusGuideView autoFocus trapFocusRight style={[styles.row, styles.guide, {top: 340}]}>
        <Item name="C1" style={{left: 100}} />
        <Item name="C2" ref={c2} style={{left: 500}} />
        <Item name="C3" style={{left: 900}} />
        <Item name="C4" style={{left: 1300}} />
      </TVFocusGuideView>
      <View style={[styles.row, {top: 560}]}>
        <Item name="B1" style={{left: 100}} nextFocusRight={top2Tag} />
      </View>
      <TVFocusGuideView destinations={[c2]} style={[styles.guide, {position: 'absolute', left: 900, top: 560, width: 800, height: 140}]}>
        <Text style={styles.note}>empty guide → C2</Text>
      </TVFocusGuideView>
    </View>
  );
}

const styles = StyleSheet.create({
  screen: {flex: 1, backgroundColor: '#101820'},
  title: {color: '#fff', fontSize: 40, margin: 40},
  row: {position: 'absolute', left: 0, right: 0, height: 140},
  guide: {borderWidth: 2, borderColor: '#456', borderStyle: 'dashed'},
  item: {position: 'absolute', top: 20, width: 300, height: 100, borderRadius: 12, backgroundColor: '#2a3a4a',
         alignItems: 'center', justifyContent: 'center'},
  focused: {backgroundColor: '#fff'},
  label: {color: '#89a', fontSize: 32, fontWeight: '700'},
  labelFocused: {color: '#101820'},
  note: {color: '#678', fontSize: 26, margin: 20},
});
