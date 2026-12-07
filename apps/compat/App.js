// Which community and official React Native libraries work on webOS, as they come from npm.
// Each check logs `COMPAT <name> PASS|FAIL <detail>` and shows a row on screen.
import React, {useEffect, useRef, useState} from 'react';
import {ScrollView, StyleSheet, Text, View} from 'react-native';
import {JS_CHECKS as ALL_JS, RENDER_CHECKS as ALL_RENDER} from './src/checks';
import SvgScreen from './src/SvgScreen';
import StackScreen from './src/StackScreen';
import SharedScreen from './src/SharedScreen';
import LayoutScreen from './src/LayoutScreen';
import LottieScreen from './src/LottieScreen';
import ControlsScreen from './src/ControlsScreen';

class Boundary extends React.Component {
  state = {error: null};
  static getDerivedStateFromError(error) { return {error}; }
  componentDidCatch(error) { this.props.onError(error); }
  render() { return this.state.error ? null : this.props.children; }
}

function short(e) {
  const s = String(e?.message ?? e);
  return s.split('\n')[0].slice(0, 160);
}

// launch with {"only": "lottie"} to run only the checks whose name contains that text
export default function App({launchParams}) {
  if (launchParams?.screen === 'svg') return <SvgScreen />;
  if (launchParams?.screen === 'stack') return <StackScreen />;
  if (launchParams?.screen === 'shared') return <SharedScreen />;
  if (launchParams?.screen === 'layout') return <LayoutScreen />;
  if (launchParams?.screen === 'lottie') return <LottieScreen />;
  if (launchParams?.screen === 'controls') return <ControlsScreen />;
  const only = typeof launchParams?.only === 'string' ? launchParams.only : '';
  const JS_CHECKS = ALL_JS.filter(c => c.name.includes(only));
  const RENDER_CHECKS = ALL_RENDER.filter(c => c.name.includes(only));
  const [results, setResults] = useState({});
  const done = useRef(new Set());
  const report = (name, ok, detail) => {
    if (done.current.has(name)) return;
    done.current.add(name);
    console.log(`COMPAT ${name} ${ok ? 'PASS' : 'FAIL'} ${detail ?? ''}`);
    setResults(r => ({...r, [name]: {ok, detail}}));
  };

  useEffect(() => {
    (async () => {
      for (const c of JS_CHECKS) {
        try {
          const detail = await Promise.race([c.run(), new Promise((_, rej) => setTimeout(() => rej(new Error('timeout 15 s')), 15000))]);
          report(c.name, true, detail);
        } catch (e) {
          report(c.name, false, short(e));
        }
      }
    })();
    // a render check that neither failed nor said ok within 20 s
    const t = setTimeout(() => RENDER_CHECKS.forEach(c => report(c.name, false, 'no result in 20 s')), 20000);
    return () => clearTimeout(t);
  }, []); // eslint-disable-line react-hooks/exhaustive-deps

  const all = [...JS_CHECKS, ...RENDER_CHECKS];
  const pass = all.filter(c => results[c.name]?.ok).length;
  const fail = all.filter(c => results[c.name] && !results[c.name].ok).length;
  useEffect(() => {
    if (pass + fail === all.length) console.log(`COMPAT SUMMARY ${pass}/${all.length} pass`);
  }, [pass, fail, all.length]);

  return (
    <View style={styles.screen}>
      <Text style={styles.title}>Library compatibility — {pass} pass, {fail} fail, {all.length - pass - fail} running</Text>
      <View style={styles.cols}>
        <ScrollView style={styles.list}>
          {all.map(c => {
            const r = results[c.name];
            return (
              <View key={c.name} style={styles.row}>
                <Text style={[styles.mark, {color: !r ? '#888' : r.ok ? '#4caf50' : '#f44336'}]}>{!r ? '…' : r.ok ? '✓' : '✗'}</Text>
                <Text style={styles.name}>{c.name}</Text>
                <Text style={styles.detail} numberOfLines={1}>{r?.detail ?? ''}</Text>
              </View>
            );
          })}
        </ScrollView>
        <View style={styles.stage}>
          {RENDER_CHECKS.map(c => (
            <View key={c.name} style={styles.cell}>
              <Text style={styles.cellLabel}>{c.name}</Text>
              <Boundary onError={e => report(c.name, false, short(e))}>
                <c.Component ok={detail => report(c.name, true, detail)} fail={e => report(c.name, false, short(e))} />
              </Boundary>
            </View>
          ))}
        </View>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  screen: {flex: 1, backgroundColor: '#101820', padding: 40},
  title: {color: '#fff', fontSize: 30, fontWeight: '700', marginBottom: 16},
  cols: {flex: 1, flexDirection: 'row'},
  list: {width: 1100, flexGrow: 0},
  row: {flexDirection: 'row', alignItems: 'center', height: 30},
  mark: {width: 30, fontSize: 22, fontWeight: '800'},
  name: {width: 360, color: '#dde', fontSize: 20},
  detail: {flex: 1, color: '#8a94a6', fontSize: 17},
  stage: {flex: 1, flexDirection: 'row', flexWrap: 'wrap', alignContent: 'flex-start', marginLeft: 20},
  cell: {width: 190, height: 150, margin: 4, backgroundColor: '#1a2633', overflow: 'hidden'},
  cellLabel: {color: '#678', fontSize: 13, margin: 4},
});
