// Pages for the checks that answer in the log: their lines, on screen as they come.
import React, {useLayoutEffect, useState} from 'react';
import {StyleSheet, Text, View} from 'react-native';
import {useTVEventHandler} from 'react-native-webos-core';
import {useAccessibilityLog, useLaunchCheck, useLifecycleLog, useMemoryLog, useNetCheck, useStorageCheck} from './App';

// The console.log lines whose first word(s) are `prefix`, while mounted (from before its children's
// effects: a layout effect)
function Log({title, hint, prefix, children}) {
  const [lines, setLines] = useState([]);
  useLayoutEffect(() => {
    const original = console.log;
    const timers = new Set();
    console.log = (...args) => {
      original(...args);
      const line = args.join(' ');
      if (!line.startsWith(prefix)) return;
      const t = setTimeout(() => { timers.delete(t); setLines(l => [...l.slice(-17), line]); }, 0); // (may be mid-render)
      timers.add(t);
    };
    return () => { console.log = original; timers.forEach(clearTimeout); };
  }, [prefix]);
  return (
    <View style={styles.root}>
      <Text style={styles.title}>{title}</Text>
      <Text style={styles.hint}>{hint}</Text>
      {lines.map((l, i) => <Text key={i} numberOfLines={2} style={styles.line}>{l}</Text>)}
      {children}
    </View>
  );
}

const page = (title, hint, prefix, useCheck) => {
  function Check({launchParams}) { useCheck(launchParams ?? {}); return null; }
  return ({launchParams}) => <Log title={title} hint={hint} prefix={prefix}><Check launchParams={launchParams} /></Log>;
};

export const Keys = page('Remote keys', 'Press keys on the remote. BACK: the menu.', 'tv event', () =>
  useTVEventHandler(e => console.log('tv event', e.eventType, e.eventKeyAction === 0 ? 'down' : 'up', e.keyCode, e.repeat ? 'repeat' : '')));
export const Lifecycle = page('Lifecycle', 'Press Home and come back, or turn the TV off and on.', 'lifecycle', useLifecycleLog);
export const Storage = page('Storage', 'Saves and reads back; "launches" counts the runs of this page.', 'storage', () => useStorageCheck(true));
export const Network = page('Network', 'Unplug or turn off Wi-Fi to see a change.', 'net', () => useNetCheck(true));
export const Accessibility = page('Accessibility', "Change the TV's accessibility settings to see events.", 'a11y', () => useAccessibilityLog(true));
export const Memory = page('Memory', 'A line a minute.', 'mem', () => useMemoryLog(true));
export const Launch = page('Open another app', 'The TV\'s Settings, after 3 s.', 'launch', p => useLaunchCheck(p.launch ?? 'com.palm.app.settings'));

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#101820', paddingHorizontal: 96, paddingTop: 64},
  title: {color: '#fff', fontSize: 48, fontWeight: '700'},
  hint: {color: '#8fa0b3', fontSize: 26, marginBottom: 28},
  line: {color: '#e8eef5', fontSize: 26, marginBottom: 8},
});
