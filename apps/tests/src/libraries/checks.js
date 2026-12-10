// The checks. Libraries are required inside each check, so one that throws while loading fails
// only its own check. Render checks call ok() once they have provably done their job.
import React, {useEffect, useRef, useState} from 'react';
import {Text, View} from 'react-native';

const TINY_LOTTIE = {
  v: '5.7.4', fr: 30, ip: 0, op: 60, w: 100, h: 100, nm: 'dot', ddd: 0, assets: [],
  layers: [{ddd: 0, ind: 1, ty: 4, nm: 'c', sr: 1, ks: {o: {a: 0, k: 100}, r: {a: 0, k: 0}, p: {a: 1, k: [{t: 0, s: [20, 50, 0], o: {x: [0.5], y: [0.5]}, i: {x: [0.5], y: [0.5]}}, {t: 60, s: [80, 50, 0]}]},
    a: {a: 0, k: [0, 0, 0]}, s: {a: 0, k: [100, 100, 100]}}, ao: 0,
    shapes: [{ty: 'gr', it: [{d: 1, ty: 'el', s: {a: 0, k: [60, 60]}, p: {a: 0, k: [0, 0]}, nm: 'e'},
      {ty: 'fl', c: {a: 0, k: [1, 0.4, 0.2, 1]}, o: {a: 0, k: 100}, r: 1, nm: 'f'},
      {ty: 'tr', p: {a: 0, k: [0, 0]}, a: {a: 0, k: [0, 0]}, s: {a: 0, k: [100, 100]}, r: {a: 0, k: 0}, o: {a: 0, k: 100},
       sk: {a: 0, k: 0}, sa: {a: 0, k: 0}, nm: 't'}], nm: 'g'}], ip: 0, op: 60, st: 0, bm: 0}],
};

export const JS_CHECKS = [
  {name: 'zustand', run: async () => {
    const {create} = require('zustand');
    const useStore = create(set => ({n: 1, inc: () => set(s => ({n: s.n + 1}))}));
    useStore.getState().inc();
    if (useStore.getState().n !== 2) throw new Error('state not updated');
    return 'store updated';
  }},
  {name: '@tanstack/react-query', run: async () => {
    const {QueryClient} = require('@tanstack/react-query');
    const v = await new QueryClient().fetchQuery({queryKey: ['x'], queryFn: async () => 42});
    return `fetchQuery -> ${v}`;
  }},
  {name: 'axios (https GET)', run: async () => {
    const axios = require('axios').default ?? require('axios');
    const r = await axios.get('https://jsonplaceholder.typicode.com/todos/1');
    return `status ${r.status}, id ${r.data.id}`;
  }},
  // the runtime's own requestAnimationFrame: at most once a display frame (React Native's ran as
  // fast as the JS thread allowed: ~350 a second), one timestamp for the frame's callbacks,
  // cancelAnimationFrame. Fewer than 60 a second while the JS thread is busy (the other checks).
  {name: 'requestAnimationFrame (display-paced)', run: () => new Promise((resolve, reject) => {
    let frames = 0, start = null, last = null, shortest = Infinity, cancelledRan = false;
    const cancelled = requestAnimationFrame(() => { cancelledRan = true; });
    cancelAnimationFrame(cancelled);
    const stamps = [];
    requestAnimationFrame(t => stamps.push(t));
    requestAnimationFrame(t => stamps.push(t));
    const tick = t => {
      if (start == null) start = t;
      if (last != null) shortest = Math.min(shortest, t - last);
      last = t;
      frames++;
      if (t - start < 1000) return requestAnimationFrame(tick);
      const perSecond = Math.round(frames * 1000 / (t - start));
      if (cancelledRan) return reject(new Error('a cancelled callback ran'));
      if (stamps.length !== 2 || stamps[0] !== stamps[1]) return reject(new Error(`one frame's timestamps differ: ${stamps}`));
      if (perSecond > 70 || shortest < 12) return reject(new Error(`${perSecond} frames a second, ${shortest.toFixed(1)} ms apart at least`));
      if (perSecond < 5) return reject(new Error(`stalled: ${perSecond} frames a second`));
      resolve(`${perSecond} frames a second, ${shortest.toFixed(1)} ms apart at least`);
    };
    requestAnimationFrame(tick);
  })},
  {name: 'date-fns', run: async () => require('date-fns').format(new Date(2026, 0, 2, 13, 5), "EEEE d MMMM yyyy HH:mm")},
  {name: 'dayjs', run: async () => require('dayjs')('2026-01-02').add(1, 'month').format('YYYY-MM-DD')},
  {name: 'lodash', run: async () => JSON.stringify(require('lodash').groupBy([1.2, 1.5, 2.1], Math.floor))},
  {name: 'immer', run: async () => {
    const {produce} = require('immer');
    const a = {list: [1]};
    const b = produce(a, d => { d.list.push(2); });
    return `${a.list.length} -> ${b.list.length}, frozen ${Object.isFrozen(b)}`;
  }},
  {name: 'uuid (crypto.getRandomValues)', run: async () => require('uuid').v4()},
  {name: 'i18next', run: async () => {
    const i18next = require('i18next').default ?? require('i18next');
    const i = i18next.createInstance();
    await i.init({lng: 'de', resources: {de: {translation: {hello: 'Hallo {{name}}'}}}});
    return i.t('hello', {name: 'TV'});
  }},
  {name: 'Intl (DateTimeFormat, Collator)', run: async () => {
    if (typeof Intl === 'undefined') throw new Error('Intl is not defined');
    const d = new Date(2026, 0, 2, 13, 5);
    const ro = Intl.DateTimeFormat().resolvedOptions();
    // the TV's zone: Intl's local hour must be Date's
    const now = new Date();
    const hour = Number(new Intl.DateTimeFormat('en', {hour: 'numeric', hourCycle: 'h23'}).format(now));
    if (hour !== now.getHours()) throw new Error(`Intl hour ${hour} vs Date ${now.getHours()} (${ro.timeZone})`);
    const de = new Intl.DateTimeFormat('de-DE', {dateStyle: 'full', timeStyle: 'short'}).format(d);
    const ja = new Intl.DateTimeFormat('ja-JP', {dateStyle: 'long'}).format(d);
    const ny = new Intl.DateTimeFormat('en-US', {timeZone: 'America/New_York', timeStyle: 'long'}).format(d);
    const sorted = ['zebra', 'Äpfel', 'apple', 'Zoo'].sort(new Intl.Collator('de').compare).join(',');
    const dp = new Intl.DateTimeFormat('en-US', {dateStyle: 'medium', timeStyle: 'short', timeZone: 'UTC'})
      .formatToParts(Date.UTC(2026, 0, 2, 13, 5)).map(p => `${p.type}:${p.value}`).join('|');
    const tr = 'istanbul'.toLocaleUpperCase('tr-TR') + '/' + 'İSTANBUL'.toLocaleLowerCase('en-US').length;
    return `${ro.locale} ${ro.timeZone} · ${de} · ${ja} · ${ny} · ${sorted} · ${d.toLocaleString()} · ${dp} · ${tr}`;
  }},
  {name: 'Intl.NumberFormat', run: async () => {
    const N = (l, o, v) => new Intl.NumberFormat(l, o).format(v);
    const s = N('de-DE', {style: 'currency', currency: 'EUR'}, 1234.5);
    if (s !== '1.234,50\u00a0€') throw new Error(`got ${JSON.stringify(s)}`);
    const parts = new Intl.NumberFormat('en-US', {style: 'currency', currency: 'USD'}).formatToParts(-1234.5)
      .map(p => `${p.type}:${p.value}`).join('|');
    return [s, N('en-IN', {}, 12345678.9), N('ja-JP', {style: 'currency', currency: 'JPY'}, 5000),
      N('en', {style: 'percent', maximumFractionDigits: 1}, 0.256), N('en', {notation: 'compact'}, 1234567),
      N('de', {notation: 'compact', compactDisplay: 'long'}, 2500000), N('en', {style: 'unit', unit: 'kilometer-per-hour'}, 88),
      N('en', {style: 'unit', unit: 'megabyte', unitDisplay: 'long'}, 1.5), N('en', {maximumSignificantDigits: 3}, 123456),
      N('en', {signDisplay: 'always'}, 5), N('ar-EG', {}, 1234.5), (1234567.891).toLocaleString(), parts].join(' · ');
  }},
  // a native module built apart from the runtime with react-native-webos/sdk (sdk/example), packaged
  // from webos/modules/ into lib/modules/ and loaded by the runtime at start
  {name: 'native module (SDK: lib/modules)', run: async () => {
    const Hello = require('react-native').TurboModuleRegistry.get('WebOSHelloNative');
    if (!Hello) throw new Error('WebOSHelloNative not loaded (is libhello_native.so in webos/modules?)');
    const sum = Hello.add(2, 3);
    let thrown = '';
    try {
      Hello.add(1);
    } catch (e) {
      thrown = String(e.message ?? e).slice(0, 40);
    }
    const elapsed = await new Promise(resolve => Hello.later(50, resolve));
    Hello.install();
    const square = global.helloNative.square(12);
    if (sum !== 5 || square !== 144 || !(elapsed >= 50)) throw new Error(`wrong: ${sum} ${square} ${elapsed}`);
    return `add 5 · hostname ${Hello.hostname()} · later ${Math.round(elapsed)} ms · square 144 (${global.helloNative.kind}) · error "${thrown}"`;
  }},
  {name: 'Intl.PluralRules / RelativeTimeFormat / ListFormat / Locale', run: async () => {
    const pr = (l, o, n) => new Intl.PluralRules(l, o).select(n);
    const plural = [pr('en', {}, 1), pr('en', {}, 2), pr('en', {type: 'ordinal'}, 2), pr('en', {type: 'ordinal'}, 3),
      pr('ru', {}, 3), pr('ru', {}, 5), pr('ar', {}, 0), pr('pl', {}, 22)].join(',');
    const cats = new Intl.PluralRules('ar').resolvedOptions().pluralCategories.join('/');
    const rtf = [new Intl.RelativeTimeFormat('en', {numeric: 'auto'}).format(-1, 'day'),
      new Intl.RelativeTimeFormat('de').format(3, 'hours'), new Intl.RelativeTimeFormat('ja', {style: 'short'}).format(-2, 'month'),
      new Intl.RelativeTimeFormat('en').formatToParts(100, 'day').map(p => `${p.type}:${p.value}`).join('|')].join(' / ');
    const lf = [new Intl.ListFormat('en').format(['a', 'b', 'c']), new Intl.ListFormat('de', {type: 'disjunction'}).format(['x', 'y']),
      new Intl.ListFormat('ja').format(['犬', '猫'])].join(' / ');
    const loc = new Intl.Locale('zh', {region: 'TW'});
    const locale = `${loc} ${loc.maximize()} ${new Intl.Locale('en-Latn-US').minimize()} ${new Intl.Locale('de-DE-u-ca-gregory').calendar}`;
    if (pr('en', {}, 1) !== 'one' || pr('ru', {}, 5) !== 'many') throw new Error(`plural rules wrong: ${plural}`);
    // i18next uses PluralRules for its _one/_other keys
    const i18next = require('i18next').default ?? require('i18next');
    const i = i18next.createInstance();
    await i.init({lng: 'ru', resources: {ru: {translation: {apple_one: '{{count}} яблоко', apple_few: '{{count}} яблока', apple_many: '{{count}} яблок'}}}});
    return `${plural} · ${cats} · ${rtf} · ${lf} · ${locale} · ${i.t('apple', {count: 3})}, ${i.t('apple', {count: 5})}`;
  }},
  {name: 'react-native-device-info', run: async () => {
    const D = require('react-native-device-info').default;
    return `${D.getModel()} · ${D.getSystemName()} ${D.getSystemVersion()} · ${await D.getUniqueId()}`;
  }},
  {name: 'react-native-localize', run: async () => {
    const L = require('react-native-localize');
    return `${L.getLocales()[0]?.languageTag} · ${L.getTimeZone()} · ${L.getCountry()}`;
  }},
  {name: 'react-native-mmkv', run: async () => {
    const M = require('react-native-mmkv');
    const s = M.createMMKV ? M.createMMKV() : new M.MMKV();
    s.set('k', 'v');
    // kept across launches (and reinstalls) in the app's data directory
    const launches = (s.getNumber('launches') ?? 0) + 1;
    s.set('launches', launches);
    const e = M.createMMKV ? M.createMMKV({id: 'secret', encryptionKey: 'k3y'}) : new M.MMKV({id: 'secret', encryptionKey: 'k3y'});
    e.set('pin', 1234);
    const buf = new Uint8Array([1, 2, 3]).buffer;
    s.set('bytes', buf);
    if (s.getString('k') !== 'v' || e.getNumber('pin') !== 1234) throw new Error('read back wrong');
    return `get -> ${s.getString('k')} · launch #${launches} · encrypted ${e.getNumber('pin')} · bytes ${new Uint8Array(s.getBuffer('bytes')).join(',')} · keys ${s.getAllKeys().sort().join(',')}`;
  }},
];

// helper: ok() after the first layout of something the library drew
function Laid({ok, detail, children, style}) {
  return <View style={[{flex: 1}, style]} onLayout={() => ok(detail)}>{children}</View>;
}

function NavCheck({ok, fail, kind}) {
  const {NavigationContainer, useNavigation} = require('@react-navigation/native');
  const create = kind === 'native-stack' ? require('@react-navigation/native-stack').createNativeStackNavigator
    : kind === 'stack' ? require('@react-navigation/stack').createStackNavigator
    : require('@react-navigation/bottom-tabs').createBottomTabNavigator;
  const Nav = React.useMemo(() => create(), [create]);
  function Home() {
    const nav = useNavigation();
    useEffect(() => { const t = setTimeout(() => nav.navigate('Details'), 500); return () => clearTimeout(t); }, [nav]);
    return <Text style={{color: '#fff'}}>Home</Text>;
  }
  function Details() {
    useEffect(() => { ok('navigated Home -> Details'); }, []);
    return <Text style={{color: '#fff'}}>Details</Text>;
  }
  return (
    <NavigationContainer onReady={() => {}} onUnhandledAction={a => fail(new Error(`unhandled ${a.type}`))}>
      <Nav.Navigator>
        <Nav.Screen name="Home" component={Home} />
        <Nav.Screen name="Details" component={Details} />
      </Nav.Navigator>
    </NavigationContainer>
  );
}

export const RENDER_CHECKS = [
  {name: 'react-native-safe-area-context', Component: ({ok}) => {
    const {SafeAreaProvider, useSafeAreaInsets} = require('react-native-safe-area-context');
    function Inner() {
      const i = useSafeAreaInsets();
      useEffect(() => { ok(`insets ${i.top},${i.right},${i.bottom},${i.left}`); }, [i]);
      return null;
    }
    return <SafeAreaProvider><Inner /></SafeAreaProvider>;
  }},
  {name: 'react-native-gesture-handler', Component: ({ok, fail}) => {
    const {GestureHandlerRootView, GestureDetector, Gesture, RectButton} = require('react-native-gesture-handler');
    // the child stands in for the view OK is pressed on: it sends the 'click' the remote's OK sends
    const Probe = props => {
      useEffect(() => { const t = setTimeout(() => props.onClick?.({nativeEvent: {}}), 300); return () => clearTimeout(t); }, []);
      return <View {...props} style={{flex: 1}} />;
    };
    const calls = [];
    const tap = Gesture.Tap()
      .onBegin(() => calls.push('begin')).onStart(() => calls.push('start'))
      .onEnd((_, success) => calls.push(`end:${success}`))
      .onFinalize(() => { calls.push('finalize'); ok(`Tap on OK: ${calls.join(' ')}`); });
    const pan = Gesture.Pan().onStart(() => fail(new Error('pan activated')));
    return (
      <GestureHandlerRootView style={{flex: 1}}>
        <GestureDetector gesture={Gesture.Simultaneous(tap, pan)}><Probe /></GestureDetector>
        <RectButton style={{height: 20}} onPress={() => {}} />
      </GestureHandlerRootView>
    );
  }},
  {name: '@react-navigation/native-stack', Component: p => <NavCheck {...p} kind="native-stack" />},
  {name: '@react-navigation/stack', Component: p => {
    const {GestureHandlerRootView} = require('react-native-gesture-handler');
    return <GestureHandlerRootView style={{flex: 1}}><NavCheck {...p} kind="stack" /></GestureHandlerRootView>;
  }},
  {name: '@react-navigation/bottom-tabs', Component: p => <NavCheck {...p} kind="tabs" />},
  {name: 'react-native-svg', Component: ({ok}) => {
    const {default: Svg, Circle, Rect} = require('react-native-svg');
    return (
      <Laid ok={ok} detail="laid out (drawn? see screen)">
        <Svg width={100} height={100} viewBox="0 0 100 100">
          <Rect x="5" y="5" width="90" height="90" rx="12" fill="#335" />
          <Circle cx="50" cy="50" r="30" fill="#ff6a3d" />
        </Svg>
      </Laid>
    );
  }},
  {name: 'react-native-linear-gradient', Component: ({ok}) => {
    const LinearGradient = require('react-native-linear-gradient').default;
    return <LinearGradient colors={['#ff6a3d', '#7c3aed']} style={{flex: 1}}><Laid ok={ok} detail="laid out (drawn? see screen)" /></LinearGradient>;
  }},
  {name: 'expo-linear-gradient', Component: ({ok}) => {
    const {LinearGradient} = require('expo-linear-gradient');
    return <LinearGradient colors={['#4fc3f7', '#0d47a1']} style={{flex: 1}}><Laid ok={ok} detail="laid out (drawn? see screen)" /></LinearGradient>;
  }},
  {name: 'react-native-reanimated', Component: ({ok, fail}) => {
    const R = require('react-native-reanimated');
    const A = R.default;
    const ref = R.useAnimatedRef();
    const x = R.useSharedValue(0);
    const half = R.useDerivedValue(() => x.value / 2);
    // a derived value, and an animation as a style value
    const style = R.useAnimatedStyle(() => ({transform: [{translateX: half.value * 2}], opacity: R.withTiming(x.value > 40 ? 1 : 0.4)}));
    useEffect(() => {
      setTimeout(() => {
        const from = R.measure(ref);
        x.value = R.withSpring(80, {}, finished => setTimeout(() => {
          const to = R.measure(ref);
          if (finished && from && to) ok(`spring to ${x.value}, the view moved ${Math.round(to.pageX - from.pageX)} px`);
          else fail(new Error(`finished ${finished}, measured ${!!from} ${!!to}`));
        }, 100));
      }, 300);
    }, []); // eslint-disable-line react-hooks/exhaustive-deps
    return <A.View ref={ref} style={[{width: 40, height: 40, backgroundColor: '#4caf50'}, style]} />;
  }},
  {name: 'lottie-react-native', Component: ({ok, fail}) => {
    const LottieView = require('lottie-react-native').default;
    // loaded, then played to the end once: 60 frames at 30 fps
    const loadedAt = useRef(0);
    return <LottieView source={TINY_LOTTIE} autoPlay loop={false} style={{flex: 1}}
                       onAnimationLoaded={() => { loadedAt.current = Date.now(); }}
                       onAnimationFinish={cancelled => cancelled ? fail(new Error('cancelled')) : ok(`loaded, played to the end in ${((Date.now() - loadedAt.current) / 1000).toFixed(1)} s (2 s animation)`)}
                       onAnimationFailure={e => fail(new Error(String(e)))} />;
  }},
  {name: 'react-native-video', Component: ({ok, fail}) => {
    const Video = require('react-native-video').default;
    return <Video source={{uri: 'https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4'}} muted paused={false}
                  style={{flex: 1}} onLoad={e => ok(`onLoad ${Math.round(e.duration)} s`)} onError={e => fail(new Error(JSON.stringify(e)))} />;
  }},
  // by remote: {"screen": "controls"}
  {name: '@react-native-picker/picker', Component: ({ok}) => {
    const {Picker} = require('@react-native-picker/picker');
    return (
      <Laid ok={ok} detail="laid out (keys: the controls screen)">
        <Picker selectedValue="b"><Picker.Item label="One" value="a" /><Picker.Item label="Two" value="b" /></Picker>
      </Laid>
    );
  }},
  {name: '@react-native-community/slider', Component: ({ok}) => {
    const Slider = require('@react-native-community/slider').default;
    return <Laid ok={ok} detail="laid out (keys: the controls screen)"><Slider value={0.4} /></Laid>;
  }},
  {name: '@shopify/flash-list', Component: ({ok}) => {
    const {FlashList} = require('@shopify/flash-list');
    const [n, setN] = useState(0);
    useEffect(() => { if (n >= 3) ok(`${n} items rendered`); }, [n]);
    return <FlashList data={Array.from({length: 30}, (_, i) => i)} estimatedItemSize={24}
                      renderItem={({item}) => { if (item < 3) setTimeout(() => setN(c => Math.max(c, item + 1))); return <Text style={{color: '#fff'}}>Row {item}</Text>; }} />;
  }},
  {name: 'react-native-webview', Component: ({ok, fail}) => {
    const {WebView} = require('react-native-webview');
    const ref = useRef(null);
    // a script before the page's own, messages both ways, then injectJavaScript's result
    const html = `<h1 id="t">hi</h1><script>
      window.addEventListener('message', e => ReactNativeWebView.postMessage('got ' + e.data));
      ReactNativeWebView.postMessage('ready ' + window.early);
    </script>`;
    const onMessage = e => {
      const d = e.nativeEvent.data;
      if (d === 'ready yes') ref.current.postMessage('ping');
      else if (d === 'got ping') ref.current.injectJavaScript("ReactNativeWebView.postMessage('text ' + document.getElementById('t').textContent)");
      else if (d === 'text hi') ok('injected before load, messages both ways, injectJavaScript');
      else fail(new Error(`unexpected message: ${d}`));
    };
    return <WebView ref={ref} source={{html}} style={{flex: 1}} injectedJavaScriptBeforeContentLoaded="window.early = 'yes';"
                    onMessage={onMessage} onError={e => fail(new Error(e.nativeEvent?.description))} />;
  }},
  {name: 'react-native-webview (https page)', Component: ({ok, fail}) => {
    const {WebView} = require('react-native-webview');
    const [title, setTitle] = useState('');
    return <WebView source={{uri: 'https://example.com/'}} style={{flex: 1}}
                    onNavigationStateChange={s => setTitle(s.title)}
                    onLoad={e => ok(`loaded ${e.nativeEvent.url}${title ? ` (${title})` : ''}`)}
                    onError={e => fail(new Error(e.nativeEvent?.description))} />;
  }},
];
