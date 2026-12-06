// Expo packages on webOS. Each check logs `EXPO <name> PASS|FAIL <detail>` and shows a row; the
// last line is `EXPO SUMMARY <pass>/<all> pass`. The views (icons, gradient, image, blur) are
// checked by eye on the screenshot.
import {MaterialIcons, Ionicons} from '@expo/vector-icons';
import * as Application from 'expo-application';
import {Asset} from 'expo-asset';
import {BlurView} from 'expo-blur';
import Constants, {ExecutionEnvironment} from 'expo-constants';
import * as Crypto from 'expo-crypto';
import * as Device from 'expo-device';
import {Directory, File, Paths} from 'expo-file-system';
import * as LegacyFS from 'expo-file-system/legacy';
import * as Font from 'expo-font';
import * as Haptics from 'expo-haptics';
import {Image} from 'expo-image';
import {activateKeepAwakeAsync, deactivateKeepAwake} from 'expo-keep-awake';
import {LinearGradient} from 'expo-linear-gradient';
import * as Linking from 'expo-linking';
import * as Localization from 'expo-localization';
import * as ScreenOrientation from 'expo-screen-orientation';
import * as SecureStore from 'expo-secure-store';
import * as SplashScreen from 'expo-splash-screen';
import {StatusBar} from 'expo-status-bar';
import * as SystemUI from 'expo-system-ui';
import {useVideoPlayer, VideoView} from 'expo-video';
import * as WebBrowser from 'expo-web-browser';
import React, {useEffect, useState} from 'react';
import {ScrollView, StyleSheet, Text, View} from 'react-native';

const eq = (a, b) => (a === b ? null : `expected ${JSON.stringify(b)}, got ${JSON.stringify(a)}`);

// each: [name, async () => null (pass) | 'why it failed']
const CHECKS = [
  ['env', async () => eq(process.env.EXPO_PUBLIC_GREETING, 'hello from .env') ?? eq(process.env.SECRET_NOT_PUBLIC, undefined)],
  ['constants', async () =>
    eq(Constants.executionEnvironment, ExecutionEnvironment.Bare) ?? eq(Constants.expoConfig?.name, 'Expo webOS test') ??
    eq(Constants.expoConfig?.extra?.answer, 42)],
  ['application', async () => eq(Application.applicationId, 'org.reactnative.webos.expo') ?? eq(Application.applicationName, 'RN Expo')],
  ['device', async () => eq(Device.osName, 'webOS') ?? eq(Device.deviceType, Device.DeviceType.TV) ?? eq(Device.brand, 'LG') ??
    (Device.totalMemory > 0 ? null : `totalMemory ${Device.totalMemory}`) ?? ((await Device.getUptimeAsync()) > 0 ? null : 'uptime')],
  ['localization', async () => {
    const [l] = Localization.getLocales();
    const [c] = Localization.getCalendars();
    if (!l?.languageTag || !l.languageCode) return `locale ${JSON.stringify(l)}`;
    if (!c?.timeZone || typeof c.uses24hourClock !== 'boolean') return `calendar ${JSON.stringify(c)}`;
    console.log(`EXPO localization ${l.languageTag} ${l.currencyCode} ${l.currencySymbol} ${l.decimalSeparator} ${c.timeZone} first ${c.firstWeekday}`);
    return null;
  }],
  ['asset', async () => {
    const asset = await Asset.fromModule(require('./assets/icon.png')).downloadAsync();
    if (!asset.localUri?.startsWith('file://')) return `localUri ${asset.localUri}`;
    return new File(asset.localUri).exists ? null : `${asset.localUri} missing`;
  }],
  ['font', async () => {
    await Font.loadAsync(MaterialIcons.font);
    await Font.loadAsync(Ionicons.font);
    return Font.isLoaded('material') && Font.isLoaded('ionicons') ? null : `loaded: ${Font.getLoadedFonts()}`;
  }],
  ['file-system', async () => {
    const dir = new Directory(Paths.document, 'expo-test');
    if (dir.exists) dir.delete();
    dir.create();
    const file = new File(dir, 'hello é 日本.txt');
    file.write('héllo 日本 ✓');
    if ((await file.text()) !== 'héllo 日本 ✓') return `text ${file.textSync()}`;
    file.write(new Uint8Array([33, 10]), {append: true});
    const bytes = await file.bytes();
    if (bytes.length !== file.size || bytes[bytes.length - 2] !== 33) return `bytes ${bytes.length} vs ${file.size}`;
    const handle = file.open();
    handle.offset = 1;
    const two = handle.readBytesSync(2); // "é" in UTF-8
    handle.close();
    if (two[0] !== 0xc3 || two[1] !== 0xa9) return `handle ${two}`;
    const copy = new File(dir, 'copy.txt');
    file.copy(copy);
    const sub = dir.createDirectory('sub');
    copy.move(sub);
    if (!copy.uri.endsWith('/sub/copy.txt') || !copy.exists) return `move ${copy.uri}`;
    const names = dir.list().map(e => e.name).sort().join(',');
    if (names !== 'hello é 日本.txt,sub') return `list ${names}`;
    if (!(Paths.availableDiskSpace > 0 && Paths.totalDiskSpace >= Paths.availableDiskSpace)) return 'disk space';
    dir.delete();
    return dir.exists ? 'still there' : null;
  }],
  ['file-system-legacy', async () => {
    const uri = `${LegacyFS.documentDirectory}legacy.bin`;
    await LegacyFS.writeAsStringAsync(uri, 'AAEC/w==', {encoding: LegacyFS.EncodingType.Base64});
    const b64 = await LegacyFS.readAsStringAsync(uri, {encoding: LegacyFS.EncodingType.Base64});
    const info = await LegacyFS.getInfoAsync(uri);
    await LegacyFS.deleteAsync(uri);
    const gone = !(await LegacyFS.getInfoAsync(uri)).exists;
    return eq(b64, 'AAEC/w==') ?? eq(info.size, 4) ?? eq(gone, true);
  }],
  ['download', async () => {
    const target = new File(Paths.cache, 'example.html');
    if (target.exists) target.delete();
    const file = await File.downloadFileAsync('https://example.com/', target);
    const text = file.textSync();
    file.delete();
    return text.includes('Example Domain') ? null : `got ${text.slice(0, 60)}`;
  }],
  ['keep-awake', async () => {
    await activateKeepAwakeAsync('expo-test');
    deactivateKeepAwake('expo-test');
    return null;
  }],
  ['haptics', async () => {
    await Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Medium);
    await Haptics.selectionAsync();
    return null;
  }],
  ['linking', async () => {
    const sub = Linking.addEventListener('url', () => {});
    sub.remove();
    const url = Linking.parse('expowebos://item/7?x=1');
    return eq(Linking.getLinkingURL(), null) ?? eq(url.hostname, 'item') ?? eq(url.path, '7') ?? eq(url.queryParams?.x, '1');
  }],
  ['web-browser', async () => eq(typeof WebBrowser.openBrowserAsync, 'function') ??
    eq((await WebBrowser.getCustomTabsSupportingBrowsersAsync()).browserPackages.length, 0)],
  ['system-ui', async () => {
    await SystemUI.setBackgroundColorAsync('#1b1f3b');
    return eq(await SystemUI.getBackgroundColorAsync(), '#1B1F3B');
  }],
  ['splash-screen', async () => {
    await SplashScreen.preventAutoHideAsync();
    await SplashScreen.hideAsync();
    return null;
  }],
  ['crypto', async () => {
    const {CryptoDigestAlgorithm: A, CryptoEncoding: E} = Crypto;
    const sha384 = Array.from(new Uint8Array(await Crypto.digest(A.SHA384, new Uint8Array([1, 2, 3, 4, 5]))).slice(0, 8),
      b => b.toString(16).padStart(2, '0')).join('');
    return eq(await Crypto.digestStringAsync(A.SHA256, 'abc'), 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad') ??
      eq(await Crypto.digestStringAsync(A.MD5, 'abc'), '900150983cd24fb0d6963f7d28e17f72') ??
      eq(await Crypto.digestStringAsync(A.SHA1, 'abc', {encoding: E.BASE64}), 'qZk+NkcGgWq6PiVxeFDCbJzQ2J0=') ??
      eq(await Crypto.digestStringAsync(A.SHA512, 'héllo wörld 👋'), 'f397f5063902e9e315399c80e124e5d37ec63cf94f015e33c39de976427373ea6868aab2305598b4c6a59625f8bb0731ae51757c20aeac03a6fdc67db8e43bd2') ??
      eq(sha384, 'd88875db0f77aad8') ??
      eq(/^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/.test(Crypto.randomUUID()), true) ??
      eq(Crypto.getRandomBytes(32).length, 32) ?? eq(Crypto.getRandomValues(new Uint32Array(4)).some(v => v !== 0), true);
  }],
  ['secure-store', async () => {
    const launches = Number(SecureStore.getItem('launches') ?? 0) + 1; // kept across launches
    SecureStore.setItem('launches', String(launches));
    console.log(`EXPO secure-store launch ${launches}`);
    await SecureStore.setItemAsync('token', 'abc-123');
    await SecureStore.setItemAsync('token', 'other', {keychainService: 'second'});
    const a = await SecureStore.getItemAsync('token');
    const b = SecureStore.getItem('token', {keychainService: 'second'});
    await SecureStore.deleteItemAsync('token');
    return eq(a, 'abc-123') ?? eq(b, 'other') ?? eq(await SecureStore.getItemAsync('token'), null) ??
      eq(await SecureStore.getItemAsync('token', {keychainService: 'second'}), 'other') ??
      eq(SecureStore.canUseBiometricAuthentication(), false);
  }],
  ['video', async () => {
    const player = videoPlayer;
    const when = (event, test = () => true, ms = 30000) => new Promise((resolve, reject) => {
      const timer = setTimeout(() => { sub.remove(); reject(new Error(`no ${event} in ${ms / 1000} s (status ${player.status}${error ? `: ${error}` : ''})`)); }, ms);
      const sub = player.addListener(event, payload => {
        if (!test(payload)) return;
        clearTimeout(timer);
        sub.remove();
        resolve(payload);
      });
    });
    let error = null;
    const errors = player.addListener('statusChange', e => { if (e.error) error = e.error.message; });
    const loaded = player.status === 'readyToPlay' ? {duration: player.duration} : await when('sourceLoad');
    if (!(loaded.duration > 40)) return `duration ${loaded.duration}`;
    const ticks = [];
    const sub = player.addListener('timeUpdate', e => ticks.push(e.currentTime));
    player.timeUpdateEventInterval = 0.5;
    const started = when('playingChange', e => e.isPlaying);
    player.play();
    await started;
    await new Promise(r => setTimeout(r, 3000));
    if (!(player.currentTime > 1)) return `currentTime ${player.currentTime} after 3 s`;
    const before = player.currentTime;
    player.seekBy(20);
    await new Promise(r => setTimeout(r, 3000));
    const after = player.currentTime;
    const stopped = when('playingChange', e => !e.isPlaying);
    player.pause();
    await stopped;
    player.timeUpdateEventInterval = 0;
    sub.remove();
    errors.remove();
    if (!(after > before + 15)) return `seekBy(20): ${before.toFixed(1)} -> ${after.toFixed(1)}`;
    if (ticks.length < 4) return `${ticks.length} timeUpdate events`;
    return eq(player.playing, false) ?? eq(player.status, 'readyToPlay');
  }],
  ['screen-orientation', async () => {
    await ScreenOrientation.lockAsync(ScreenOrientation.OrientationLock.LANDSCAPE);
    return eq(await ScreenOrientation.getOrientationAsync(), ScreenOrientation.Orientation.LANDSCAPE_LEFT);
  }],
];

const VIDEO = 'https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4';
let videoPlayer = null; // the 'video' check's, made by useVideoPlayer below

export default function App() {
  const [results, setResults] = useState({});
  videoPlayer = useVideoPlayer(VIDEO, player => {
    player.muted = true;
    player.addListener('statusChange', e => e.error && console.log(`EXPO video error: ${e.error.message}`));
  });
  useEffect(() => {
    let pass = 0;
    (async () => {
      for (const [name, check] of CHECKS) {
        let why;
        try {
          why = await check();
        } catch (e) {
          why = `threw ${e?.message ?? e}`;
        }
        if (!why) pass++;
        console.log(`EXPO ${name} ${why ? 'FAIL' : 'PASS'} ${why ?? ''}`);
        setResults(r => ({...r, [name]: why ?? 'ok'}));
      }
      console.log(`EXPO SUMMARY ${pass}/${CHECKS.length} pass`);
    })();
  }, []);
  return (
    <LinearGradient colors={['#1b1f3b', '#3a1c4a']} start={{x: 0, y: 0}} end={{x: 1, y: 1}} style={styles.root}>
      <StatusBar style="light" />
      <View style={styles.side}>
        <Text style={styles.title}>Expo on webOS</Text>
        <Text style={styles.sub}>{Constants.expoConfig?.name} · {Device.modelName} · {Localization.getLocales()[0]?.languageTag}</Text>
        <View style={styles.icons}>
          <MaterialIcons name="home" size={64} color="#ffd166" />
          <MaterialIcons name="settings" size={64} color="#06d6a0" />
          <Ionicons name="play-circle" size={64} color="#ef476f" />
          <Ionicons name="tv-outline" size={64} color="#118ab2" />
        </View>
        <View style={styles.pictures}>
          <Image source={require('./assets/icon.png')} style={styles.picture} contentFit="contain" />
          <View style={styles.blurBox}>
            <Image source={require('./assets/icon.png')} style={StyleSheet.absoluteFill} contentFit="cover" />
            <BlurView intensity={60} tint="dark" style={styles.blur}><Text style={styles.blurText}>BlurView</Text></BlurView>
          </View>
          <VideoView player={videoPlayer} style={styles.video} contentFit="cover" />
        </View>
      </View>
      <ScrollView style={styles.list}>
        {CHECKS.map(([name]) => (
          <Text key={name} style={[styles.row, results[name] && (results[name] === 'ok' ? styles.pass : styles.fail)]}>
            {results[name] === 'ok' ? '✓' : results[name] ? '✗' : '…'} {name}{results[name] && results[name] !== 'ok' ? `: ${results[name]}` : ''}
          </Text>
        ))}
      </ScrollView>
    </LinearGradient>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, flexDirection: 'row', padding: 60},
  side: {flex: 1},
  title: {fontSize: 56, fontWeight: '700', color: '#fff'},
  sub: {fontSize: 24, color: '#cbd5e1', marginTop: 8},
  icons: {flexDirection: 'row', gap: 24, marginTop: 40},
  pictures: {flexDirection: 'row', gap: 24, marginTop: 40},
  picture: {width: 160, height: 160},
  blurBox: {width: 260, height: 160, borderRadius: 16, overflow: 'hidden'},
  blur: {flex: 1, alignItems: 'center', justifyContent: 'center'},
  video: {width: 284, height: 160, borderRadius: 16},
  blurText: {fontSize: 28, color: '#fff', fontWeight: '600'},
  list: {flex: 1, marginLeft: 40},
  row: {fontSize: 24, color: '#94a3b8', marginBottom: 10},
  pass: {color: '#86efac'},
  fail: {color: '#fca5a5'},
});
