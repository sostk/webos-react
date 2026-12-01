import React, {useState} from 'react';
import {View, Text, Pressable, StyleSheet} from 'react-native';

function Button({title, onPress, preferred}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable
      hasTVPreferredFocus={preferred}
      onFocus={() => setFocused(true)}
      onBlur={() => setFocused(false)}
      onPress={onPress}
      style={[styles.button, focused && styles.buttonFocused]}>
      <Text style={[styles.buttonText, focused && styles.buttonTextFocused]}>{title}</Text>
    </Pressable>
  );
}

export default function App() {
  const [count, setCount] = useState(0);
  return (
    <View style={styles.root}>
      <Text style={styles.title}>__APP_TITLE__</Text>
      <Text style={styles.subtitle}>React Native on LG webOS · pressed {count} times</Text>
      <View style={styles.row}>
        <Button title="Press me" preferred onPress={() => setCount(c => c + 1)} />
        <Button title="Reset" onPress={() => setCount(0)} />
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#0b1016', alignItems: 'center', justifyContent: 'center'},
  title: {color: '#fff', fontSize: 72, fontWeight: 'bold'},
  subtitle: {color: '#9fb3c8', fontSize: 32, marginTop: 12},
  row: {flexDirection: 'row', marginTop: 64},
  button: {paddingHorizontal: 48, paddingVertical: 20, marginHorizontal: 16, borderRadius: 16, backgroundColor: '#1c2530'},
  buttonFocused: {backgroundColor: '#61dafb', transform: [{scale: 1.08}]},
  buttonText: {color: '#fff', fontSize: 32, fontWeight: '600'},
  buttonTextFocused: {color: '#0b1016'},
});
