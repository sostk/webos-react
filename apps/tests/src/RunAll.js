// Every automatic suite, one after the other, then their results. Logs `TESTS ALL <suite> n/m`
// each and `TESTS ALL DONE`.
import React, {useState} from 'react';
import {StyleSheet, Text, View} from 'react-native';

const SUITES = [
  ['Libraries', () => require('./libraries/App').default],
  ['Expo', () => require('./expo/App').default],
];

export default function RunAll() {
  const [results, setResults] = useState([]);
  const next = SUITES[results.length];
  if (next) {
    const [name, load] = next;
    const Suite = load();
    return (
      <Suite key={name} launchParams={{}} onDone={r => {
        console.log(`TESTS ALL ${name} ${r.pass}/${r.all}`);
        if (results.length + 1 === SUITES.length) console.log('TESTS ALL DONE');
        setResults([...results, r]);
      }} />
    );
  }
  return (
    <View style={styles.root}>
      <Text style={styles.title}>Results</Text>
      {results.map((r, i) => (
        <View key={i} style={styles.suite}>
          <Text style={[styles.score, {color: r.failed.length ? '#fca5a5' : '#86efac'}]}>{SUITES[i][0]}: {r.pass} of {r.all} passed</Text>
          {r.failed.map(name => <Text key={name} style={styles.failed}>✗ {name}</Text>)}
        </View>
      ))}
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#101820', padding: 96},
  title: {color: '#fff', fontSize: 56, fontWeight: '700'},
  suite: {marginTop: 36},
  score: {fontSize: 40, fontWeight: '600'},
  failed: {color: '#e8eef5', fontSize: 26, marginTop: 8, marginLeft: 32},
});
