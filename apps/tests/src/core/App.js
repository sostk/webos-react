import React, {useEffect, useState, memo} from 'react';
import {View, Text, Image, Pressable, ScrollView, FlatList, BackHandler, Platform, Animated, Easing, TextInput, Alert, StyleSheet, TurboModuleRegistry, AppState, Linking, Modal, ActivityIndicator, Switch, Keyboard, AccessibilityInfo} from 'react-native';
import NetInfo from '@react-native-community/netinfo';
import {Luna, Video, useKeepAwake, addRelaunchListener, useTVEventHandler, getPreviousCrash, launchApp, isAppInstalled} from 'react-native-webos-core';
import AsyncStorage, {createAsyncStorage} from '@react-native-async-storage/async-storage';

import FocusScreen from './FocusScreen';
const DOT = require('./assets/dot.png');
const PALETTE = ['#e63946', '#f4a261', '#2a9d8f', '#457b9d', '#8338ec', '#d4a20b', '#06d6a0', '#ef476f'];
const ROWS = ['Continue watching', 'Trending now', 'New releases', 'Documentaries', 'Kids & family', 'Live sports', 'Music', 'Award winners']
  .map((title, r) => ({title, items: Array.from({length: 24}, (_, i) => ({id: `${r}-${i}`, label: `${title.split(' ')[0]} ${i + 1}`, color: PALETTE[(r + i) % PALETTE.length]}))}));

const Card = memo(function Card({item, preferred, onSelect}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable hasTVPreferredFocus={preferred} onFocus={() => setFocused(true)} onBlur={() => setFocused(false)}
      onPress={() => onSelect(item.label)} style={[styles.card, {backgroundColor: item.color}, focused && styles.cardFocused]}>
      <Image source={{uri: `https://picsum.photos/seed/${item.id}/480/270`}} style={styles.poster} resizeMode="cover" />
      <View style={styles.scrim} />
      <Text style={styles.cardTitle} numberOfLines={1}>{item.label}</Text>
    </Pressable>
  );
});

function Row({row, rowIndex, onSelect}) {
  return (
    <View style={styles.row}>
      <Text style={styles.rowTitle}>{row.title}</Text>
      <FlatList horizontal data={row.items} keyExtractor={it => it.id} initialNumToRender={8} windowSize={5}
        renderItem={({item, index}) => <Card item={item} preferred={rowIndex === 0 && index === 0} onSelect={onSelect} />}
        contentContainerStyle={styles.rowContent} showsHorizontalScrollIndicator={false} />
    </View>
  );
}

// the player's status, on its own: every progress report re-rendering the rows kept the JS thread busy (C1)
function PlayerTitle({name, paused, setter}) {
  const [status, setStatus] = useState('');
  useEffect(() => { setter.current = setStatus; return () => { setter.current = null; }; }, [setter]);
  return <Text style={styles.playerTitle}>{name} · {status || 'loading…'}{paused ? ' · paused' : ''} · ▶ ❚❚ ◀◀ ▶▶ ■ on the remote · BACK to close</Text>;
}

function LiveBadge() {
  const pulse = React.useRef(new Animated.Value(0)).current;
  useEffect(() => {
    Animated.loop(Animated.sequence([
      Animated.timing(pulse, {toValue: 1, duration: 700, easing: Easing.inOut(Easing.quad), useNativeDriver: true}),
      Animated.timing(pulse, {toValue: 0, duration: 700, easing: Easing.inOut(Easing.quad), useNativeDriver: true}),
    ])).start();
  }, [pulse]);
  const scale = pulse.interpolate({inputRange: [0, 1], outputRange: [1, 1.15]});
  const opacity = pulse.interpolate({inputRange: [0, 1], outputRange: [0.6, 1]});
  return (
    <Animated.View style={[styles.live, {opacity, transform: [{scale}]}]}>
      <Text style={styles.liveText}>● LIVE</Text>
    </Animated.View>
  );
}

const DEFAULT_VIDEO = 'https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4';

// launch with {"screen":"bidi"}: right-to-left and mixed-direction text
const BIDI_SAMPLES = [
  {label: 'Arabic + Latin + digits (natural)', text: 'تطبيق React Native على webOS، الإصدار 0.88 (تجريبي).'},
  {label: 'Hebrew (natural)', text: 'שלום עולם! גרסה 2.5 של האפליקציה.'},
  {label: 'English with an Arabic phrase', text: 'The title "مرحبا بالعالم" means hello world.'},
  {label: 'Arabic, two lines (wraps right to left)', text: 'هذا نص عربي طويل يجب أن يلتف إلى سطر ثانٍ عندما لا يتسع العرض، ويبقى محاذياً إلى اليمين.', width: 700},
  {label: 'textAlign: left on Arabic', text: 'محاذاة إلى اليسار', align: 'left'},
  {label: 'writingDirection: rtl on Latin', text: 'abc 123 (rtl base)', dir: 'rtl'},
];

// Modal, ActivityIndicator, Switch, shadows and gradients: {"screen":"components"} ({"modal":true} opens the modal)
function ComponentsScreen({openModal}) {
  const [modal, setModal] = useState(openModal);
  const [on, setOn] = useState(true);
  const [loading, setLoading] = useState(true);
  const C = componentStyles;
  return (
    <View style={C.screen}>
      <Text style={C.h1}>Components</Text>
      <View style={C.row}>
        <View style={C.cell}><ActivityIndicator size="large" color="#4fc3f7" animating={loading} /><Text style={C.label}>large</Text></View>
        <View style={C.cell}><ActivityIndicator /><Text style={C.label}>small, default colour</Text></View>
        <View style={C.cell}><ActivityIndicator size={72} color="#ff7043" /><Text style={C.label}>size 72</Text></View>
        <FocusButton title={loading ? 'Stop spinner' : 'Start spinner'} onPress={() => setLoading(l => !l)} />
      </View>
      <View style={C.row}>
        <Switch value={on} onValueChange={v => { console.log('switch', v); setOn(v); }} />
        <Text style={C.label}>Switch: {on ? 'on' : 'off'}</Text>
        <Switch value={!on} disabled trackColor={{false: '#555', true: '#7cb342'}} thumbColor="#fff" />
        <Text style={C.label}>disabled</Text>
      </View>
      <View style={C.row}>
        <View style={[C.card, {shadowColor: '#000', shadowOffset: {width: 0, height: 12}, shadowOpacity: 0.6, shadowRadius: 24}]}><Text style={C.label}>shadow*</Text></View>
        <View style={[C.card, {boxShadow: '0 16px 32px rgba(0,0,0,0.7)'}]}><Text style={C.label}>boxShadow</Text></View>
        <View style={[C.card, {boxShadow: '0 0 24px 4px #4fc3f7'}]}><Text style={C.label}>glow</Text></View>
        <View style={[C.card, {experimental_backgroundImage: 'linear-gradient(135deg, #ff7043, #8e24aa)'}]}><Text style={C.label}>linear-gradient</Text></View>
        <View style={[C.card, {experimental_backgroundImage: 'radial-gradient(circle, #4fc3f7, #0d47a1)'}]}><Text style={C.label}>radial-gradient</Text></View>
        <View style={[C.card, {boxShadow: 'inset 0 0 20px 2px rgba(79,195,247,0.8)', borderWidth: 2, borderColor: '#4fc3f7'}]}><Text style={C.label}>inset + border</Text></View>
        <View style={[C.card, {experimental_backgroundImage: 'linear-gradient(to bottom right, #ffd54f, #ff7043 40%, transparent)'}]}><Text style={C.label}>to bottom right</Text></View>
      </View>
      <FocusButton preferred title="Open modal" onPress={() => setModal(true)} />
      <Modal visible={modal} transparent animationType="fade" onRequestClose={() => { console.log('modal onRequestClose'); setModal(false); }}
             onShow={() => console.log('modal shown')} onDismiss={() => console.log('modal dismissed')}>
        <View style={C.backdrop}>
          <View style={C.sheet}>
            <Text style={C.h1}>A modal</Text>
            <Text style={C.label}>BACK or the button closes it. Focus stays inside.</Text>
            <FocusButton preferred title="Close" onPress={() => setModal(false)} />
          </View>
        </View>
      </Modal>
    </View>
  );
}

function FocusButton({title, onPress, preferred}) {
  const [focused, setFocused] = useState(false);
  const C = componentStyles;
  return (
    <Pressable hasTVPreferredFocus={preferred} onPress={onPress} onFocus={() => setFocused(true)} onBlur={() => setFocused(false)}
               style={[C.button, focused && C.focused]}>
      <Text style={[C.buttonText, focused && {color: '#06121a'}]}>{title}</Text>
    </Pressable>
  );
}

const componentStyles = StyleSheet.create({
  screen: {flex: 1, backgroundColor: '#101820', padding: 60, gap: 40},
  h1: {color: '#fff', fontSize: 40, fontWeight: '700'},
  row: {flexDirection: 'row', alignItems: 'center', gap: 40},
  cell: {alignItems: 'center', gap: 10, width: 220},
  label: {color: '#ddd', fontSize: 24},
  card: {width: 240, height: 140, borderRadius: 16, backgroundColor: '#263238', alignItems: 'center', justifyContent: 'center'},
  button: {paddingHorizontal: 32, paddingVertical: 16, borderRadius: 12, backgroundColor: '#37474f', alignSelf: 'flex-start'},
  focused: {backgroundColor: '#4fc3f7'},
  buttonText: {color: '#fff', fontSize: 28},
  backdrop: {flex: 1, backgroundColor: 'rgba(0,0,0,0.6)', alignItems: 'center', justifyContent: 'center'},
  sheet: {width: 900, padding: 48, gap: 24, borderRadius: 24, backgroundColor: '#1e2a33'},
});

function BidiScreen() {
  return (
    <View style={{flex: 1, backgroundColor: '#101820', padding: 60}}>
      {BIDI_SAMPLES.map(s => (
        <View key={s.label} style={{marginBottom: 26}}>
          <Text style={{color: '#7f93a8', fontSize: 22}}>{s.label}</Text>
          <Text style={{color: '#e8eef5', fontSize: 38, width: s.width ?? 1500, backgroundColor: '#1b2836',
                        textAlign: s.align, writingDirection: s.dir}}>{s.text}</Text>
        </View>
      ))}
    </View>
  );
}

// launch with {"audioLanguage":"de"} (audio track), {"seekTo":30} (seek 3 s after load, onSeek),
// {"audioLanguageLater":"fr"} (switch 8 s after load), {"loadTimeout":ms} (onError when the media never loads)
// launch with {"screen":"input"} ({"prompt":"name"|"pin"|"later"} opens an Alert.prompt): multiline TextInput (grows / fixed numberOfLines), single line,
// submitBehavior, and the events they send. {"noFocus":true}: no field starts focused (OK starts the edit).
// Keyboard events are logged; {"dismissAfter": ms}: Keyboard.dismiss() that long after the panel is up
function InputScreen({prompt, noFocus, dismissAfter}) {
  const [log, setLog] = useState([]);
  const note = line => { console.log('input', line); setLog(l => [...l.slice(-7), line]); };
  // every TV key event is logged: each down should get its up, even one that starts an edit
  useTVEventHandler(evt => console.log('tv event', evt.eventType, evt.eventKeyAction === 0 ? 'down' : 'up', evt.keyCode));
  useEffect(() => {
    const subs = ['keyboardWillShow', 'keyboardDidShow', 'keyboardWillHide', 'keyboardDidHide'].map(name =>
      Keyboard.addListener(name, e => {
        console.log('keyboard', name, JSON.stringify(e.endCoordinates), 'isVisible', Keyboard.isVisible());
        if (name === 'keyboardDidShow' && dismissAfter) setTimeout(() => { console.log('keyboard', 'dismiss()'); Keyboard.dismiss(); }, dismissAfter);
      }));
    return () => subs.forEach(s => s.remove());
  }, [dismissAfter]);
  const [name, setName] = useState('Living room TV');
  const askName = () => Alert.prompt('Rename', 'A name for this TV', [
    {text: 'Cancel', style: 'cancel', onPress: t => note(`prompt cancel: ${JSON.stringify(t)}`)},
    {text: 'Save', onPress: t => { setName(t); note(`prompt save: ${JSON.stringify(t)}`); }},
  ], 'plain-text', name);
  const askPin = () => Alert.prompt('PIN', 'Enter the parental PIN', pin => note(`pin: ${JSON.stringify(pin)}`), 'secure-text');
  useEffect(() => { // "later": while the notes field is being edited
    if (prompt === 'name') askName();
    else if (prompt === 'pin') askPin();
    else if (prompt === 'later') setTimeout(askName, 4000);
  }, []); // eslint-disable-line
  const [notes, setNotes] = useState('');
  const field = {color: '#e8eef5', fontSize: 30, backgroundColor: '#1b2836', borderRadius: 10, width: 760,
                 paddingHorizontal: 16, paddingVertical: 10, marginBottom: 8};
  const label = {color: '#7f93a8', fontSize: 22, marginTop: 18, marginBottom: 6};
  return (
    <View style={{flex: 1, backgroundColor: '#101820', padding: 60, flexDirection: 'row'}}>
      <View>
        <Text style={label}>multiline, grows with its text (Enter = new line, BACK = done)</Text>
        <TextInput style={field} multiline placeholder="Notes…" placeholderTextColor="#6b7c8f" value={notes}
          onChangeText={t => { setNotes(t); note(`notes: ${JSON.stringify(t)}`); }}
          onSelectionChange={e => { const {start, end} = e.nativeEvent.selection; note(`notes selection: ${start}-${end}`); }}
          onEndEditing={e => note(`notes end: ${e.nativeEvent.text.split('\n').length} lines`)} autoFocus={!noFocus && (!prompt || prompt === 'later')} />
        <Text style={label}>multiline, numberOfLines 4 (scrolls to the caret)</Text>
        <TextInput style={field} multiline numberOfLines={4} defaultValue={'one\ntwo\nthree'} selection={{start: 4, end: 7}}
          onEndEditing={e => note(`fixed end: ${JSON.stringify(e.nativeEvent.text)}`)} />
        <Text style={label}>multiline, submitBehavior "submit"</Text>
        <TextInput style={field} multiline submitBehavior="submit"
          onSubmitEditing={e => note(`submit: ${JSON.stringify(e.nativeEvent.text)}`)} />
        <Text style={label}>single line (Enter submits and closes)</Text>
        <TextInput style={field} placeholder="Search" placeholderTextColor="#6b7c8f"
          onSubmitEditing={e => note(`single submit: ${JSON.stringify(e.nativeEvent.text)}`)} />
      </View>
      <View style={{marginLeft: 60, flex: 1}}>
        <Text style={label}>Alert.prompt</Text>
        <View style={{flexDirection: 'row', marginBottom: 20}}>
          <Pressable onPress={askName} style={({focused}) => [{padding: 14, borderRadius: 10, marginRight: 16,
            backgroundColor: focused ? '#2d5f74' : '#1b2836'}]}>
            <Text style={{color: '#e8eef5', fontSize: 26}}>Rename: {name}</Text>
          </Pressable>
          <Pressable onPress={askPin} style={({focused}) => [{padding: 14, borderRadius: 10,
            backgroundColor: focused ? '#2d5f74' : '#1b2836'}]}>
            <Text style={{color: '#e8eef5', fontSize: 26}}>PIN…</Text>
          </Pressable>
        </View>
        <Text style={label}>events</Text>
        {log.map((l, i) => <Text key={i} style={{color: '#e8eef5', fontSize: 24}}>{l}</Text>)}
      </View>
    </View>
  );
}

// launch with {"cycle":true}: the player steps through resizeMode / volume / mute / rate, 8 s each
const VIDEO_STEPS = [
  {name: 'contain', resizeMode: 'contain'},
  {name: 'cover', resizeMode: 'cover'},
  {name: 'stretch', resizeMode: 'stretch'},
  {name: 'volume 0.3', volume: 0.3},
  {name: 'muted', muted: true},
  {name: 'rate 2', rate: 2},
  {name: 'rate 1', rate: 1},
];

function useVideoSteps(enabled) {
  const [step, setStep] = useState(0);
  useEffect(() => {
    if (!enabled) return undefined;
    console.log('video step', VIDEO_STEPS[0].name);
    const id = setInterval(() => setStep(s => {
      const next = Math.min(s + 1, VIDEO_STEPS.length - 1);
      if (next !== s) console.log('video step', VIDEO_STEPS[next].name);
      return next;
    }), 8000);
    return () => clearInterval(id);
  }, [enabled]);
  return enabled ? VIDEO_STEPS[step] : {};
}

// AppState, relaunches and deep links in the log ("lifecycle ..." lines)
export function useLifecycleLog() {
  useEffect(() => {
    const log = (...a) => console.log('lifecycle', ...a);
    log('AppState', AppState.currentState);
    Linking.getInitialURL().then(url => log('initial URL', url));
    const subs = [
      AppState.addEventListener('change', s => log('AppState', s)),
      AppState.addEventListener('blur', () => log('blur')),
      AppState.addEventListener('focus', () => log('focus')),
      Linking.addEventListener('url', e => log('url', e.url)),
      addRelaunchListener(params => log('relaunch', JSON.stringify(params))),
    ];
    return () => subs.forEach(s => s.remove());
  }, []);
}

// AsyncStorage (DB8 underneath): a launch counter that should survive relaunches and reboots, and
// a round of the library's calls; results go to the log as "storage ..." lines
export function useStorageCheck(enabled) {
  useEffect(() => {
    if (!enabled) return;
    const log = (...a) => console.log('storage', ...a);
    (async () => {
      try {
        let t = Date.now();
        const launches = Number(await AsyncStorage.getItem('launches') ?? 0) + 1;
        await AsyncStorage.setItem('launches', String(launches));
        log('launches', launches, `(${Date.now() - t} ms)`);
        // v2's callback module shares v3's legacy store
        const v2 = TurboModuleRegistry.get('RNCAsyncStorage');
        await new Promise(done => v2.multiGet(['launches', 'none'], (errors, result) => {
          log('v2 multiGet', JSON.stringify(errors), JSON.stringify(result));
          v2.getAllKeys((error, keys) => { log('v2 getAllKeys', JSON.stringify(error), keys.length); done(); });
        }));

        const db = createAsyncStorage('check');
        await db.clear();
        await db.setMany({a: '1', b: '2', 'key with spaces/and:colons': 'ü€😀'});
        await db.removeItem('b');
        log('keys', JSON.stringify((await db.getAllKeys()).sort()));
        log('getMany', JSON.stringify(await db.getMany(['a', 'b', 'key with spaces/and:colons'])));

        await AsyncStorage.setItem('merge', JSON.stringify({x: 1, nested: {a: 1}}));
        await TurboModuleRegistry.get('RNAsyncStorage').legacy_multiMerge([['merge', JSON.stringify({y: 2, nested: {b: 2}})]]);
        log('merge', await AsyncStorage.getItem('merge'));

        for (const size of [60e3, 500e3, 2e6]) {
          const big = 'x'.repeat(size);
          t = Date.now();
          try {
            await db.setItem('big', big);
            log('big', size, 'stored', `(${Date.now() - t} ms)`);
          } catch (e) {
            log('big', size, 'failed', e.message.slice(0, 200));
          }
        }
        await db.removeItem('big');

        t = Date.now();
        const many = {};
        for (let i = 0; i < 1000; i++) many[`item${i}`] = `value ${i}`;
        await db.setMany(many);
        log('setMany 1000', `${Date.now() - t} ms`, (await db.getAllKeys()).length, 'keys');
      } catch (e) {
        log('FAILED', e.name, e.message);
      }
    })();
  }, [enabled]);
}

// Errors and crashes: a previous native crash is logged at launch; an app's error reporter (here a
// log line) sees JS errors through ErrorUtils. {"crash":"js"} throws from a timer, {"crash":"render"}
// from a render: both fatal, so the error screen shows.
function useCrashReporting(kind) {
  useEffect(() => {
    const crash = getPreviousCrash();
    if (crash) console.log('previous crash', crash.name, 'at', new Date(crash.time).toISOString(), 'backtrace', crash.backtrace.length, 'lines, log', crash.log.length, 'lines; last:', crash.log[crash.log.length - 1]);
    const previous = global.ErrorUtils.getGlobalHandler();
    global.ErrorUtils.setGlobalHandler((error, isFatal) => {
      console.log('reporter got', isFatal ? 'fatal' : 'soft', 'error:', error?.message);
      previous(error, isFatal);
    });
    if (kind === 'js') setTimeout(() => { throw new Error('test crash from a timer'); }, 1500);
    return () => global.ErrorUtils.setGlobalHandler(previous);
  }, [kind]);
}

// {"net": true}: @react-native-community/netinfo's state and changes in the log
export function useNetCheck(enabled) {
  useEffect(() => {
    if (!enabled) return undefined;
    const log = (...a) => console.log('net', ...a);
    NetInfo.fetch().then(s => log('fetch', JSON.stringify(s)));
    NetInfo.fetch('wifi').then(s => log('fetch wifi', s.type, s.isConnected));
    return NetInfo.addEventListener(s => log('change', s.type, 'connected', s.isConnected, 'internet', s.isInternetReachable));
  }, [enabled]);
}

// {"launch": appId}: isAppInstalled, then launchApp after 3 s (with {"from": "tests"})
export function useLaunchCheck(appId) {
  useEffect(() => {
    if (!appId) return;
    (async () => {
      console.log('launch', appId, 'installed', await isAppInstalled(appId), '; no.such.app installed', await isAppInstalled('no.such.app'));
      setTimeout(() => launchApp(appId, {from: 'tests'}).then(() => console.log('launch', 'ok'), e => console.log('launch', 'failed', e.message)), 3000);
    })();
  }, [appId]);
}

// {"screen":"effects"}: CSS filter on views, text and images (nested: composed), drop-shadow, and
// Android elevation drawn as shadows
function EffectsScreen() {
  const img = {uri: 'https://picsum.photos/seed/rnwebos-fx/320/200'};
  const label = {color: '#cdd6e0', fontSize: 22, marginTop: 8};
  const tile = (name, filter) => (
    <View key={name} style={{alignItems: 'center'}}>
      <View style={{filter, alignItems: 'center'}}>
        <Image source={img} style={{width: 240, height: 150, borderRadius: 10}} />
        <View style={{flexDirection: 'row', marginTop: 8, gap: 6}}>
          {['#ff6a3d', '#4fc3f7', '#9ccc65', '#ffca28'].map(c => <View key={c} style={{width: 54, height: 24, backgroundColor: c, borderRadius: 4}} />)}
        </View>
        <Text style={{color: '#ff6a3d', fontSize: 24, fontWeight: 'bold'}}>Orange text</Text>
      </View>
      <Text style={label}>{name}</Text>
    </View>
  );
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016', padding: 48}}>
      <View style={{flexDirection: 'row', flexWrap: 'wrap', gap: 28}}>
        {tile('none', undefined)}
        {tile('grayscale(1)', 'grayscale(1)')}
        {tile('sepia(1)', 'sepia(1)')}
        {tile('hue-rotate(120deg)', 'hue-rotate(120deg)')}
        {tile('invert(1)', 'invert(1)')}
        {tile('brightness(1.6)', 'brightness(1.6)')}
        {tile('contrast(0.4)', 'contrast(0.4)')}
        {tile('saturate(3) + opacity(.6)', 'saturate(3) opacity(0.6)')}
        {tile('array: grayscale + brightness', [{grayscale: 1}, {brightness: 0.6}])}
        <View style={{alignItems: 'center'}}>
          <View style={{filter: 'invert(1)'}}><View style={{filter: 'hue-rotate(180deg)'}}>
            <Image source={img} style={{width: 240, height: 150, borderRadius: 10}} />
          </View></View>
          <Text style={label}>nested: invert + hue-rotate(180deg)</Text>
        </View>
      </View>
      <View style={{flexDirection: 'row', gap: 56, marginTop: 28, alignItems: 'center', backgroundColor: '#cfd8e3', padding: 28, borderRadius: 16}}>
        {[2, 6, 12, 24].map(e => (
          <View key={e} style={{width: 200, height: 110, backgroundColor: '#fff', borderRadius: 12, elevation: e, alignItems: 'center', justifyContent: 'center'}}>
            <Text style={{fontSize: 26, color: '#123'}}>elevation {e}</Text>
          </View>
        ))}
        <View style={{width: 200, height: 110, backgroundColor: '#e8eef5', borderRadius: 12, elevation: 12, shadowColor: '#ff6a3d', alignItems: 'center', justifyContent: 'center'}}>
          <Text style={{fontSize: 22, color: '#123'}}>12, shadowColor</Text>
        </View>
        <View style={{width: 200, height: 110, backgroundColor: '#4fc3f7', borderRadius: 12, filter: 'drop-shadow(8px 8px 6px #ff6a3d)', alignItems: 'center', justifyContent: 'center'}}>
          <Text style={{fontSize: 22, color: '#123'}}>drop-shadow</Text>
        </View>
      </View>
      <View style={{flexDirection: 'row', gap: 28, marginTop: 36}}>
        {[
          ['stripes 40px', {backgroundImage: 'linear-gradient(45deg, #ff6a3d 25%, transparent 25%, transparent 50%, #ff6a3d 50%, #ff6a3d 75%, transparent 75%)', backgroundSize: '40px 40px'}],
          ['no-repeat, center', {backgroundImage: 'radial-gradient(circle, #ffca28 0%, #ff6a3d 60%, transparent 62%)', backgroundSize: '90px 90px', backgroundRepeat: 'no-repeat', backgroundPosition: 'center'}],
          ['repeat-x, bottom', {backgroundImage: 'linear-gradient(to bottom, #4fc3f7, #0d47a1)', backgroundSize: '30px 40px', backgroundRepeat: 'repeat-x', backgroundPosition: 'bottom'}],
          ['two layers', {backgroundImage: 'radial-gradient(circle, #fff 0%, #fff 20%, transparent 22%), linear-gradient(90deg, #7c3aed 50%, #4fc3f7 50%)', backgroundSize: '20px 20px, 80px 80px'}],
          ['round (3 per row)', {backgroundImage: 'radial-gradient(circle, #9ccc65 0%, #9ccc65 45%, transparent 47%)', backgroundSize: '70px 70px', backgroundRepeat: 'round'}],
          ['right 10px top 20%', {backgroundImage: 'linear-gradient(#e8eef5, #e8eef5)', backgroundSize: '50px 50px', backgroundRepeat: 'no-repeat', backgroundPosition: 'right 10px top 20%'}],
        ].map(([name, bg]) => (
          <View key={name} style={{alignItems: 'center'}}>
            <View style={[{width: 200, height: 160, backgroundColor: '#1a2230', borderRadius: 12}, bg]} />
            <Text style={label}>{name}</Text>
          </View>
        ))}
      </View>
    </View>
  );
}

// {"screen":"guidance"}: what Audio Guidance says about each focusable (the runtime logs
// "[a11y] speak: ..." while the TV's Audio Guidance is on); the last one opens an Alert
function GuidanceScreen() {
  const [subtitles, setSubtitles] = useState(true);
  const [status, setStatus] = useState('Ready');
  const [quality, setQuality] = useState(0);
  const [warning, setWarning] = useState('');
  useEffect(() => { const t = setTimeout(() => setWarning('Connection lost'), 3000); return () => clearTimeout(t); }, []);
  const load = () => { setStatus('Loading…'); setTimeout(() => setStatus('Loaded 12 items'), 1500); };
  const card = ({focused}) => ({width: 300, height: 140, borderRadius: 14, padding: 18, justifyContent: 'center',
    backgroundColor: focused ? '#4fc3f7' : '#22303f'});
  const t = {color: '#fff', fontSize: 26};
  return (
    <View style={{flex: 1, backgroundColor: '#101820', padding: 60, flexDirection: 'row', flexWrap: 'wrap', gap: 30}}>
      <Pressable style={card} hasTVPreferredFocus><Text style={t}>Movies</Text></Pressable>
      <Pressable style={card} accessibilityLabel="Play trailer" accessibilityRole="button"><Text style={t}>▶</Text></Pressable>
      <Pressable style={card} role="checkbox" accessibilityState={{checked: subtitles}} onPress={() => setSubtitles(v => !v)}>
        <Text style={t}>Subtitles {subtitles ? '✓' : ''}</Text>
      </Pressable>
      <Pressable style={card} accessibilityRole="tab" accessibilityState={{selected: true}}>
        <Text style={t}>Series</Text><Text style={[t, {fontSize: 18}]}>12 new</Text>
      </Pressable>
      <Pressable style={card} accessibilityRole="button" disabled accessibilityHint="Requires sign-in"><Text style={t}>Buy</Text></Pressable>
      <Pressable style={card}>
        <Text style={t}>Visible</Text>
        <View accessibilityElementsHidden><Text style={[t, {fontSize: 18}]}>Hidden</Text></View>
      </Pressable>
      <Pressable style={card} accessibilityLabel="Volume" accessibilityRole="adjustable" accessibilityValue={{min: 0, max: 10, now: 7}}>
        <Text style={t}>Volume 7</Text>
      </Pressable>
      <Pressable style={card} accessibilityRole="button"
        onPress={() => Alert.alert('Delete recording?', "This can't be undone.", [{text: 'Cancel', style: 'cancel'}, {text: 'Delete', style: 'destructive'}])}>
        <Text style={t}>Delete</Text>
      </Pressable>
      <Pressable style={card} accessibilityRole="button" onPress={load}><Text style={t}>Load</Text></Pressable>
      <Text nativeID="qualityLabel" style={[t, {width: 120}]}>Quality</Text>
      <Pressable style={card} aria-labelledby="qualityLabel" onPress={() => setQuality(q => (q + 1) % 3)}>
        <Text style={t}>{['HD', '4K', 'SD'][quality]}</Text>
      </Pressable>
      <View accessibilityLiveRegion="polite" style={{width: 300, justifyContent: 'center'}}><Text style={t}>{status}</Text></View>
      <Text aria-live="assertive" style={[t, {color: '#ff6a3d', width: 300}]}>{warning}</Text>
    </View>
  );
}

// {"screen":"textshadow"}: textShadow* on Text: offset only (iOS's default colour), coloured,
// blurred, a glow (no offset), per span, on translucent text, and in a scaled view
function TextShadowScreen() {
  const label = {color: '#8fa0b3', fontSize: 20, marginTop: 6};
  const big = {fontSize: 56, fontWeight: 'bold', color: '#fff'};
  const tile = (name, style, text = 'Shadow') => (
    <View key={name} style={{width: 380, alignItems: 'flex-start'}}>
      <Text style={[big, style]}>{text}</Text>
      <Text style={label}>{name}</Text>
    </View>
  );
  return (
    <View style={{flex: 1, backgroundColor: '#3a4a5c', padding: 60, flexDirection: 'row', flexWrap: 'wrap', gap: 40}}>
      {tile('offset 4,4 (default colour)', {textShadowOffset: {width: 4, height: 4}})}
      {tile('offset 6,6 #ff6a3d', {textShadowOffset: {width: 6, height: 6}, textShadowColor: '#ff6a3d'})}
      {tile('offset 4,4 radius 8 black', {textShadowOffset: {width: 4, height: 4}, textShadowRadius: 8, textShadowColor: '#000'})}
      {tile('glow: radius 16 #4fc3f7', {textShadowRadius: 16, textShadowColor: '#4fc3f7'})}
      <View style={{width: 380}}>
        <Text style={big}>Per <Text style={{textShadowOffset: {width: -5, height: 5}, textShadowColor: '#9ccc65'}}>span</Text> only</Text>
        <Text style={label}>span: offset -5,5 #9ccc65</Text>
      </View>
      {tile('translucent text', {color: 'rgba(255,255,255,0.4)', textShadowOffset: {width: 4, height: 4}, textShadowColor: '#000'})}
      {tile('colour, no offset/radius: none', {textShadowColor: '#ff6a3d'})}
      <View style={{width: 380, transform: [{scale: 1.3}], transformOrigin: 'left top'}}>
        {tile('scale 1.3, radius 6', {textShadowOffset: {width: 3, height: 3}, textShadowRadius: 6, textShadowColor: '#000'})}
      </View>
      {tile('multi-line, centred', {fontSize: 40, textAlign: 'center', textShadowOffset: {width: 3, height: 3}, textShadowRadius: 4, textShadowColor: '#000'},
        'Two lines of\ncentred text')}
      <View style={{width: 380}}>
        <TextInput defaultValue="Input shadow" style={{fontSize: 40, color: '#fff', width: 360, height: 64,
          textShadowOffset: {width: 4, height: 4}, textShadowRadius: 3, textShadowColor: '#ff6a3d'}} />
        <Text style={label}>TextInput, offset 4,4 radius 3</Text>
      </View>
      <View style={{width: 380}}>
        <View style={{filter: 'drop-shadow(6px 6px 4px #000)', flexDirection: 'row', alignItems: 'center', gap: 16}}>
          <Image source={{uri: 'https://picsum.photos/seed/rnwebos-ds/200/200'}} style={{width: 90, height: 90, borderRadius: 45}} />
          <Text style={[big, {fontSize: 44}]}>Drop</Text>
        </View>
        <Text style={label}>drop-shadow: round image + text, no background</Text>
      </View>
      <View style={{width: 380}}>
        <View style={{filter: 'drop-shadow(0px 0px 10px #4fc3f7)', flexDirection: 'row', gap: 12}}>
          {[0, 1, 2].map(i => <View key={i} style={{width: 60, height: 60, borderRadius: 30, borderWidth: 6, borderColor: '#fff'}} />)}
        </View>
        <Text style={label}>drop-shadow glow: rings (children), no blur offset</Text>
      </View>
      <View style={{width: 380}}>
        <View style={{filter: 'drop-shadow(6px 6px 0px #ff6a3d)', backgroundColor: '#22303f', borderRadius: 12, padding: 12}}>
          <Text style={[big, {fontSize: 36}]}>Boxed</Text>
        </View>
        <Text style={label}>drop-shadow with a background: the box's</Text>
      </View>
      <View style={{width: 380}}>
        {['drop-shadow(4px 4px 0px #ff6a3d) drop-shadow(4px 4px 0px #4fc3f7)', 'drop-shadow(4px 4px 2px #ff6a3d) drop-shadow(4px 4px 2px #4fc3f7)', 'drop-shadow(4px 4px 2px #ff6a3d) blur(1px)'].map(f =>
          <View key={f} style={{filter: f}}><Text style={[big, {fontSize: 32}]}>Chained</Text></View>)}
        <Text style={label}>chains: 2 shadows sharp, 2 blurred, shadow + blur</Text>
      </View>
    </View>
  );
}

// {"screen":"blur"}: filter blur() (offscreen, nested, large radius) and elevation shadows at the
// top and bottom of the screen (Android's offset grows lower down)
function BlurScreen() {
  const img = {uri: 'https://picsum.photos/seed/rnwebos-fx/320/200'};
  const label = {color: '#cdd6e0', fontSize: 22, marginTop: 8};
  const content = (
    <View style={{alignItems: 'center'}}>
      <Image source={img} style={{width: 240, height: 150, borderRadius: 10}} />
      <Text style={{color: '#ff6a3d', fontSize: 28, fontWeight: 'bold', marginTop: 6}}>Blurred text</Text>
    </View>
  );
  const tile = (name, filter, inner) => (
    <View key={name} style={{alignItems: 'center'}}>
      <View style={{filter}}>{inner ?? content}</View>
      <Text style={label}>{name}</Text>
    </View>
  );
  const cards = y => (
    <View style={{position: 'absolute', left: 0, right: 0, top: y, flexDirection: 'row', justifyContent: 'center', gap: 60,
      backgroundColor: '#cfd8e3', paddingVertical: 30}}>
      {[4, 12, 24].map(e => (
        <View key={e} style={{width: 220, height: 90, backgroundColor: '#fff', borderRadius: 12, elevation: e, alignItems: 'center', justifyContent: 'center'}}>
          <Text style={{fontSize: 24, color: '#123'}}>elevation {e}</Text>
        </View>
      ))}
    </View>
  );
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016'}}>
      {cards(0)}
      <View style={{flexDirection: 'row', gap: 40, paddingHorizontal: 60, top: 200}}>
        {tile('none', undefined)}
        {tile('blur(2px)', 'blur(2px)')}
        {tile('blur(8px)', 'blur(8px)')}
        {tile('blur(24px)', 'blur(24px)')}
        {tile('nested 2 + 6', 'blur(2px)', <View style={{filter: 'blur(6px)'}}>{content}</View>)}
        {tile('blur + grayscale', 'blur(4px) grayscale(1)')}
      </View>
      {cards(900)}
    </View>
  );
}

// {"screen":"fonts"}: fonts the app ships (assets/fonts via react-native.config.js): DejaVu Serif
// Regular and Bold, asked for by family + weight/style, PostScript name and file name
function FontsScreen() {
  const line = {color: '#e8eef5', fontSize: 40, marginBottom: 14};
  const rows = [
    ['family, 400', {fontFamily: 'DejaVu Serif'}],
    ['family, 700 (its Bold file)', {fontFamily: 'DejaVu Serif', fontWeight: '700'}],
    ['family, 900 (nearest: Bold)', {fontFamily: 'DejaVu Serif', fontWeight: '900'}],
    ['family, 300 (nearest: Regular)', {fontFamily: 'DejaVu Serif', fontWeight: '300'}],
    ['family, italic (synthetic)', {fontFamily: 'DejaVu Serif', fontStyle: 'italic'}],
    ['family, bold italic (Bold, slanted)', {fontFamily: 'DejaVu Serif', fontWeight: 'bold', fontStyle: 'italic'}],
    ['PostScript name DejaVuSerif-Bold', {fontFamily: 'DejaVuSerif-Bold'}],
    ['file name DejaVuSerif', {fontFamily: 'DejaVuSerif'}],
    ['unknown family (the TV\'s font)', {fontFamily: 'No Such Font'}],
  ];
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016', paddingHorizontal: 96, paddingTop: 64}}>
      {rows.map(([label, style]) => <Text key={label} style={[line, style]}>Quick brown fox · {label}</Text>)}
    </View>
  );
}

// {"a11y": true}: AccessibilityInfo's answers (the TV's accessibility settings) and its events,
// an announcement, and whether the app may use the TV's speech service
export function useAccessibilityLog(on) {
  useEffect(() => {
    if (!on) return;
    const q = ['isScreenReaderEnabled', 'isHighTextContrastEnabled', 'isGrayscaleEnabled', 'isInvertColorsEnabled',
               'isReduceTransparencyEnabled', 'isReduceMotionEnabled', 'isBoldTextEnabled', 'isAccessibilityServiceEnabled'];
    Promise.all(q.map(name => AccessibilityInfo[name]().then(v => `${name}=${v}`, e => `${name} rejected: ${e.message}`)))
      .then(r => console.log('a11y', r.join(' ')));
    const subs = ['screenReaderChanged', 'highTextContrastChanged', 'grayscaleChanged', 'invertColorsChanged',
                  'reduceTransparencyChanged', 'announcementFinished']
      .map(name => AccessibilityInfo.addEventListener(name, v => console.log('a11y event', name, JSON.stringify(v))));
    AccessibilityInfo.announceForAccessibility('Hello from React Native');
    Luna.call('luna://com.webos.service.tts/getStatus', {})
      .then(r => console.log('a11y tts', JSON.stringify(r.status)), e => console.log('a11y tts refused', e.message));
    return () => subs.forEach(s => s.remove());
  }, [on]);
}

// {"mem": true}: the JS heap (Hermes) once a minute, for soak tests
export function useMemoryLog(enabled) {
  useEffect(() => {
    if (!enabled || !global.HermesInternal?.getInstrumentedStats) return undefined;
    const log = () => {
      const s = global.HermesInternal.getInstrumentedStats();
      const mb = n => (n / 1048576).toFixed(1);
      console.log('mem js heap', mb(s.js_heapSize), 'MB, allocated', mb(s.js_allocatedBytes), 'MB, external', mb(s.js_externalBytes ?? 0), 'MB, collections', s.js_numGCs);
    };
    log();
    const t = setInterval(log, 60000);
    return () => clearInterval(t);
  }, [enabled]);
}

function ThrowOnRender() {
  throw new Error('test crash from a render');
}

export default function App({launchParams = {}}) {
  useCrashReporting(launchParams.crash);
  useNetCheck(!!launchParams.net);
  useLaunchCheck(launchParams.launch);
  useMemoryLog(!!launchParams.mem);
  useAccessibilityLog(!!launchParams.a11y);
  useStorageCheck(!!launchParams.storage);
  useLifecycleLog(); // {"storage": true}: AsyncStorage checks in the log
  useKeepAwake('launch-param', {isEnabled: !!launchParams.keepAwake}); // {"keepAwake": true}: hold off the screensaver
  if (launchParams.crash === 'render') return <ThrowOnRender />;
  if (launchParams.screen === 'imageclip') { const ImageClipScreen = require('./ImageClipScreen').default; return <ImageClipScreen />; }
  if (launchParams.screen === 'bidi') return <BidiScreen />;
  if (launchParams.screen === 'focus') return <FocusScreen />;
  if (launchParams.screen === 'fonts') return <FontsScreen />;
  if (launchParams.screen === 'effects') return <EffectsScreen />;
  if (launchParams.screen === 'blur') return <BlurScreen />;
  if (launchParams.screen === 'textshadow') return <TextShadowScreen />;
  if (launchParams.screen === 'guidance') return <GuidanceScreen />;
  if (launchParams.screen === 'input') return <InputScreen prompt={launchParams.prompt} noFocus={!!launchParams.noFocus} dismissAfter={launchParams.dismissAfter} />;
  if (launchParams.screen === 'components') return <ComponentsScreen openModal={!!launchParams.modal} />;
  const videoUri = launchParams.video || DEFAULT_VIDEO; // launch with {"video": URL} to try another file
  const [selected, setSelected] = useState(null);
  const [query, setQuery] = useState('');
  const confirmPlay = label =>
    Alert.alert(`Play “${label}”?`, 'This opens the player. Use the remote to choose.', [
      {text: 'Cancel', style: 'cancel', onPress: () => console.log('alert: cancel')},
      {text: 'Play', onPress: () => { console.log('alert: play', label); setSelected(label); setPlaying(label); }},
    ]);
  const [searchFocused, setSearchFocused] = useState(false);
  const [model, setModel] = useState('');
  useEffect(() => {
    Luna.call('luna://com.webos.service.tv.systemproperty/getSystemInfo', {keys: ['modelName', 'firmwareVersion']})
      .then(r => { console.log('luna reply', JSON.stringify(r)); setModel(`${r.modelName} · fw ${r.firmwareVersion}`); })
      .catch(e => { console.log('luna error', e.message); setModel('luna: ' + e.message.slice(0, 60)); });
  }, []);
  const [playing, setPlaying] = useState(launchParams.play ? "Launch video" : null); // {"play": true}: straight to the player
  const videoStep = useVideoSteps(!!launchParams.cycle && !!playing);
  const statusSetter = React.useRef(null);
  const setVideoStatus = text => statusSetter.current?.(text);
  const [videoPaused, setVideoPaused] = useState(false); // {"pauseAt": seconds}: pauses there (compare frame, time, subtitle)
  const videoRef = React.useRef(null);
  const videoTime = React.useRef(0);
  // The remote's media keys drive the player; every key event is logged ("tv event ...")
  useTVEventHandler(evt => {
    console.log('tv event', evt.eventType, evt.eventKeyAction === 0 ? 'down' : 'up', evt.keyCode, evt.repeat ? 'repeat' : '');
    if (!playing || evt.eventKeyAction !== 0) return;
    switch (evt.eventType) {
      case 'play': setVideoPaused(false); break;
      case 'pause': setVideoPaused(true); break;
      case 'playPause': setVideoPaused(p => !p); break;
      case 'stop': setPlaying(null); break;
      case 'rewind': videoRef.current?.seek(Math.max(0, videoTime.current - 10)); break;
      case 'fastForward': videoRef.current?.seek(videoTime.current + 10); break;
    }
  });
  const [audioLanguage, setAudioLanguage] = useState(launchParams.audioLanguage);
  useEffect(() => {
    const sub = BackHandler.addEventListener('hardwareBackPress', () => {
      if (playing) { setPlaying(null); return true; }
      if (selected) { setSelected(null); return true; }
      return false;
    });
    return () => sub.remove();
  }, [selected, playing]);
  return (
    <View style={styles.root}>
      <View style={styles.header}>
        <LiveBadge />
        <Image source={DOT} style={styles.dot} />
        <Text style={styles.brand}>React Native <Text style={styles.brandAccent}>webOS · monorepo</Text></Text>
        <Text style={styles.status}>
          {selected ? `Selected: ${selected}` : `${model} · Platform.OS=${Platform.OS} ${Platform.Version} · isTV=${Platform.isTV}`}
        </Text>
      </View>
      <View style={styles.searchRow}>
        <TextInput
          style={[styles.search, searchFocused && styles.searchFocused]}
          placeholder="Search rows…"
          placeholderTextColor="#6b7c8f"
          value={query}
          onChangeText={setQuery}
          onFocus={() => setSearchFocused(true)}
          onBlur={() => setSearchFocused(false)}
          onSubmitEditing={e => console.log('search submitted:', e.nativeEvent.text)}
          maxLength={40}
        />
        <Text style={styles.scripts}>नमस्ते संसार · क्षत्रिय श्री · مرحبا بالعالم · สวัสดีชาวโลก</Text>
      </View>
      <ScrollView style={styles.scroll} contentContainerStyle={styles.scrollContent}>
        {ROWS.filter(row => row.title.toLowerCase().includes(query.trim().toLowerCase())).map((row, i) =>
          <Row key={row.title} row={row} rowIndex={i} onSelect={confirmPlay} />)}
      </ScrollView>
      {playing && (
        <View style={styles.player}>
          <Video
            ref={videoRef}
            style={[styles.video, launchParams.videoBox]}
            selectedAudioTrack={audioLanguage ? {type: 'language', value: audioLanguage} : undefined}
            loadTimeout={launchParams.loadTimeout}
            onSeek={e => console.log('video seek', JSON.stringify(e))}
            repeat
            resizeMode={videoStep.resizeMode ?? launchParams.resizeMode}
            volume={videoStep.volume ?? launchParams.volume}
            muted={videoStep.muted ?? launchParams.muted}
            rate={videoStep.rate ?? launchParams.rate}
            source={{uri: videoUri, drm: launchParams.drm, headers: launchParams.headers, startPosition: launchParams.startPosition}} // {"startPosition": ms, "headers": {}}, {"drm": {"type": "playready", "licenseServer": URL}}
            // {"subtitles": URL of a .vtt/.srt}; {"textTrack": "en"} (language), "index:N" or "off"; default: the TV's caption setting
            textTracks={launchParams.subtitles ? [{title: 'Sidecar', language: launchParams.subtitlesLanguage ?? 'en', uri: launchParams.subtitles}] : undefined}
            selectedTextTrack={launchParams.textTrack === 'off' ? {type: 'disabled'}
              : /^index:/.test(launchParams.textTrack ?? '') ? {type: 'index', value: Number(launchParams.textTrack.slice(6))}
              : launchParams.textTrack ? {type: 'language', value: launchParams.textTrack} : undefined}
            onTextTracks={e => console.log('video textTracks', JSON.stringify(e.textTracks))}
            subtitleDelay={launchParams.subtitleDelay} // {"subtitleDelay": ms}: the subtitles later (earlier if negative)
            onTextTrackDataChanged={e => console.log('video subtitle', videoTime.current?.toFixed(2), JSON.stringify(e.subtitleTracks))}
            onLoad={e => {
              console.log('video load', JSON.stringify(e));
              setVideoStatus(`loaded ${e.duration.toFixed(1)}s`);
              if (launchParams.seekTo != null) setTimeout(() => videoRef.current?.seek(launchParams.seekTo), 3000);
              if (launchParams.audioLanguageLater) setTimeout(() => setAudioLanguage(launchParams.audioLanguageLater), 8000);
            }}
            paused={videoPaused}
            onProgress={e => {
              videoTime.current = e.currentTime;
              setVideoStatus(`${e.currentTime.toFixed(2)} / ${e.duration.toFixed(1)} s`);
              if (launchParams.pauseAt != null && !videoPaused && e.currentTime >= launchParams.pauseAt) setVideoPaused(true);
            }}
            onEnd={() => { console.log('video end'); setVideoStatus('ended'); }}
            onError={e => { console.log('video error', JSON.stringify(e)); setVideoStatus('error'); }}
            onMediaEvent={e => { const k = Object.keys(e)[0]; if (k === 'warning') console.log('media warning', e.warning.errorText); else if (k !== 'currentTime' && k !== 'bufferRange') console.log('media event', k); }}
          />
          <PlayerTitle name={playing} paused={videoPaused} setter={statusSetter} />
        </View>
      )}
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#0b1016'},
  header: {height: 140, paddingHorizontal: 96, flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between'},
  brand: {color: '#fff', fontSize: 48, fontWeight: 'bold'},
  brandAccent: {color: '#61dafb'},
  status: {color: '#9fb3c8', fontSize: 28},
  dot: {position: 'absolute', left: 60, top: 64, width: 24, height: 24, borderRadius: 12},
  live: {position: 'absolute', left: 96, top: 12, backgroundColor: '#e63946', borderRadius: 8, paddingHorizontal: 12, paddingVertical: 2},
  liveText: {color: '#fff', fontSize: 20, fontWeight: 'bold'},
  scroll: {flex: 1},
  player: {position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.85)',
           alignItems: 'center', justifyContent: 'center'},
  video: {width: 1280, height: 720, borderRadius: 16},
  playerTitle: {color: '#fff', fontSize: 30, marginTop: 24},
  searchRow: {paddingHorizontal: 96, marginBottom: 20},
  search: {width: 640, fontSize: 30, color: '#ffffff', backgroundColor: '#18222e', borderRadius: 12,
           paddingHorizontal: 20, paddingVertical: 12, borderWidth: 3, borderColor: 'transparent'},
  searchFocused: {borderColor: '#61dafb'},
  scripts: {position: 'absolute', left: 780, top: 10, color: '#e8eef5', fontSize: 34},
  scrollContent: {paddingBottom: 120},
  row: {marginBottom: 36},
  rowTitle: {color: '#e8eef5', fontSize: 34, fontWeight: '600', marginLeft: 96, marginBottom: 16},
  rowContent: {paddingHorizontal: 96, paddingVertical: 14},
  card: {width: 320, height: 180, borderRadius: 18, marginRight: 28, padding: 20, justifyContent: 'flex-end',
         borderWidth: 4, borderColor: 'transparent', opacity: 0.75},
  cardFocused: {borderColor: '#ffffff', opacity: 1, transform: [{scale: 1.1}]},
  cardTitle: {color: '#fff', fontSize: 30, fontWeight: 'bold'},
  poster: {position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, borderRadius: 14},
  scrim: {position: 'absolute', left: 0, right: 0, bottom: 0, height: 80, borderBottomLeftRadius: 14,
          borderBottomRightRadius: 14, backgroundColor: 'rgba(0,0,0,0.45)'},
});
