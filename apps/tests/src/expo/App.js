// Expo packages on webOS. Each check logs `EXPO <name> PASS|FAIL <detail>` and shows a row; the
// last line is `EXPO SUMMARY <pass>/<all> pass`. The views (icons, gradient, image, blur) are
// checked by eye on the screenshot.
import {MaterialIcons, Ionicons} from '@expo/vector-icons';
import * as Application from 'expo-application';
import {AudioModule, createAudioPlayer, createAudioPlaylist, setAudioModeAsync} from 'expo-audio';
import {fetch as expoFetch} from 'expo/fetch';
import RCTNetworking from 'react-native/Libraries/Network/RCTNetworking';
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
import * as SQLite from 'expo-sqlite';
import Storage from 'expo-sqlite/kv-store';
import {StatusBar} from 'expo-status-bar';
import * as SystemUI from 'expo-system-ui';
import {useVideoPlayer, VideoView} from 'expo-video';
import * as WebBrowser from 'expo-web-browser';
import React, {useEffect, useState} from 'react';
import {DeviceEventEmitter, Image as RNImage, ScrollView, StyleSheet, Text, TurboModuleRegistry, View} from 'react-native';
import {dgram, Luna, Video} from 'react-native-webos-core';

const eq = (a, b) => (a === b ? null : `expected ${JSON.stringify(b)}, got ${JSON.stringify(a)}`);

// each: [name, async () => null (pass) | 'why it failed']
const CHECKS = [
  ['env', async () => eq(process.env.EXPO_PUBLIC_GREETING, 'hello from .env') ?? eq(process.env.SECRET_NOT_PUBLIC, undefined)],
  ['constants', async () =>
    eq(Constants.executionEnvironment, ExecutionEnvironment.Bare) ?? eq(Constants.expoConfig?.name, 'Expo webOS test') ??
    eq(Constants.expoConfig?.extra?.answer, 42)],
  ['application', async () => eq(Application.applicationId, 'org.reactnative.webos.tests') ?? eq(Application.applicationName, 'RN Tests')],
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
  ['fetch-stream', async () => { // the body in parts, as the server sends them (2 s)
    const res = await expoFetch('https://httpbingo.org/sse?count=5&duration=2s&delay=0s');
    if (res.status !== 200) return `status ${res.status}`;
    const reader = res.body.getReader(), decoder = new TextDecoder(), at = [];
    let text = '';
    for (;;) {
      const {done, value} = await reader.read();
      if (done) break;
      at.push(Date.now());
      text += decoder.decode(value, {stream: true});
    }
    const events = text.match(/^data:/gm)?.length ?? 0, spread = at[at.length - 1] - at[0];
    return events === 5 && spread > 1000 ? null : `${events} events in ${at.length} parts over ${spread} ms`;
  }],
  ['cookies', async () => { // one jar for fetch and expo/fetch, kept across launches (cookies with an expiry)
    const base = 'https://httpbingo.org';
    const jar = async (init, get = fetch) => {
      const j = await (await get(`${base}/cookies`, init)).json();
      return j.cookies ?? j;
    };
    const atLaunch = await jar();
    console.log(`EXPO cookies at launch: ${JSON.stringify(atLaunch)}`);
    const cleared = await new Promise(r => RCTNetworking.clearCookies(r));
    const empty = await jar();
    await fetch(`${base}/cookies/set?rnw=1`); // a session cookie
    await fetch(`${base}/response-headers?Set-Cookie=${encodeURIComponent('keep=1; Max-Age=3600; Path=/')}`);
    const viaFetch = await jar();
    const viaExpo = await jar({}, expoFetch);
    const omitted = await jar({credentials: 'omit'}, expoFetch);
    return eq(cleared, true) ?? eq(JSON.stringify(empty), '{}') ?? eq(viaFetch.rnw, '1') ?? eq(viaFetch.keep, '1') ??
      eq(viaExpo.rnw, '1') ?? eq(JSON.stringify(omitted), '{}') ??
      (atLaunch.rnw ? 'a session cookie was kept across launches' : null);
  }],
  ['udp', async () => { // a datagram to a socket of the app's own, and the error of a closed one
    const a = dgram.createSocket('udp4'), b = dgram.createSocket({type: 'udp4'});
    try {
      const got = new Promise((resolve, reject) => {
        a.on('message', (msg, from) => resolve([msg.toString(), msg.toString('hex'), from]));
        setTimeout(() => reject(new Error('no datagram in 3 s')), 3000);
      });
      await new Promise(r => a.bind(0, '127.0.0.1', r));
      const {port} = a.address();
      const sent = await new Promise(r => b.send('héllo', port, '127.0.0.1', (e, n) => r(e ? e.message : n)));
      const [text, hex, from] = await got;
      const replied = new Promise(r => b.on('message', m => r(m.toString())));
      a.send('back', from.port, from.address);
      const back = await replied;
      a.close();
      const closed = await new Promise(r => { try { a.send('x', port, '127.0.0.1', e => r(e?.message)); } catch (e) { r(e.message); } });
      return eq(sent, 6) ?? eq(text, 'héllo') ?? eq(hex, '68c3a96c6c6f') ?? eq(from.address, '127.0.0.1') ?? eq(back, 'back') ??
        (/NOT_RUNNING/.test(closed) ? null : `a closed socket sent: ${closed}`);
    } finally {
      a.close();
      b.close();
    }
  }],
  ['image-data-uri', async () => { // an <Image> from a data: URI (a 2 × 1 BMP)
    const bmp = 'Qk0+AAAAAAAAADYAAAAoAAAAAgAAAAEAAAABABgAAAAAAAgAAAAAAAAAAAAAAAAAAAAAAAAAAAD/AP8AAAA=';
    const loaded = await new Promise(resolve => {
      const timer = setTimeout(() => resolve('no load in 5 s'), 5000);
      setProbeImage({source: {uri: `data:image/bmp;base64,${bmp}`},
        onLoad: e => { clearTimeout(timer); resolve(e.nativeEvent?.source ?? {}); },
        onError: e => { clearTimeout(timer); resolve(`error ${JSON.stringify(e.nativeEvent)}`); }});
    });
    setProbeImage(null);
    return typeof loaded === 'string' ? loaded : eq(loaded.width, 2) ?? eq(loaded.height, 1);
  }],
  ['upload', async () => { // a file as the body, and in a form
    const file = new File(Paths.cache, 'upload.txt');
    file.write('héllo upload');
    const raw = await file.upload('https://httpbingo.org/put', {httpMethod: 'PUT', headers: {'Content-Type': 'text/plain'}});
    const form = await LegacyFS.uploadAsync('https://httpbingo.org/post', file.uri,
      {uploadType: LegacyFS.FileSystemUploadType.MULTIPART, fieldName: 'doc', parameters: {a: '1'}});
    file.delete();
    const sent = JSON.parse(form.body);
    return eq(raw.status, 200) ?? eq(JSON.parse(raw.body).data, 'héllo upload') ?? eq(String(sent.form?.a), '1') ?? eq(String(sent.files?.doc), 'héllo upload');
  }],
  ['download-pause', async () => { // paused part-way, resumed, with progress
    const target = new File(Paths.cache, 'sintel.mp4');
    if (target.exists) target.delete();
    let reports = 0, pause;
    const half = new Promise(resolve => { pause = resolve; });
    const task = File.createDownloadTask(VIDEO, target, {onProgress: ({bytesWritten}) => { reports++; if (bytesWritten > 0) pause(); }});
    const first = task.downloadAsync();
    await Promise.race([half, first]);
    let file;
    if (task.state === 'active') {
      await task.pauseAsync();
      file = task.state === 'paused' ? await task.resumeAsync() : await first;
    } else file = await first;
    const size = file?.size;
    file?.delete();
    return size === 4372373 && reports > 0 ? null : `size ${size}, ${reports} progress reports, ${task.state}`;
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
  ['crypto-aes', async () => {
    // NIST GCM test cases 2 and 14 (zero key, IV and block), then a round trip with additional data
    const zeros = n => new Uint8Array(n);
    const hexOf = b => Array.from(b, x => x.toString(16).padStart(2, '0')).join('');
    const k128 = await Crypto.AESEncryptionKey.import(zeros(16));
    const s128 = await Crypto.aesEncryptAsync(zeros(16), k128, {nonce: {bytes: zeros(12)}});
    const k256 = await Crypto.AESEncryptionKey.import('00'.repeat(32), 'hex');
    const s256 = await Crypto.aesEncryptAsync(zeros(16), k256, {nonce: {bytes: zeros(12)}});
    const key = await Crypto.AESEncryptionKey.generate(Crypto.AESKeySize.AES192);
    const text = 'aGVsbG8gd2ViT1M='; // "hello webOS"
    const sealed = await Crypto.aesEncryptAsync(text, key, {additionalData: 'aGVhZGVy', tagLength: 12});
    const back = Crypto.AESSealedData.fromCombined(await sealed.combined('base64'), {ivLength: 12, tagLength: 12});
    const plain = await Crypto.aesDecryptAsync(back, key, {additionalData: 'aGVhZGVy', output: 'base64'});
    const other = await Crypto.AESEncryptionKey.generate(Crypto.AESKeySize.AES192);
    const wrong = await Crypto.aesDecryptAsync(back, other).then(() => 'decrypted', e => e.code);
    return eq(hexOf(await s128.ciphertext()), '0388dace60b6a392f328c2b971b2fe78') ??
      eq(hexOf(await s128.tag()), 'ab6e47d42cec13bdf53a67b21257bddf') ??
      eq(hexOf(await s256.ciphertext()), 'cea7403d4d606b6e074ec5d3baf39d18') ??
      eq(hexOf(await s256.tag()), 'd0d1c8a799996bf0265b98b5d48ab919') ??
      eq(k256.size, 256) ?? eq(key.size, 192) ?? eq((await key.bytes()).length, 24) ??
      eq(sealed.combinedSize, 12 + 11 + 12) ?? eq(plain, text) ?? eq(wrong, 'ERR_CRYPTO_AES');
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
  ['sqlite', async () => {
    const db = await SQLite.openDatabaseAsync('test.db', {enableChangeListener: true});
    const changes = [];
    const sub = SQLite.addDatabaseChangeListener(e => changes.push(`${e.typeId}:${e.tableName}:${e.rowId}`));
    // kept across launches
    await db.execAsync('CREATE TABLE IF NOT EXISTS launches (n INTEGER); INSERT INTO launches VALUES (1);');
    const {launches} = await db.getFirstAsync('SELECT count(*) AS launches FROM launches');
    console.log(`EXPO sqlite launch ${launches} (SQLite ${(await db.getFirstAsync('SELECT sqlite_version() AS v')).v}; ` +
      `added: ${TurboModuleRegistry.get('WebOSSQLite')?.added()})`);
    await db.execAsync(`DROP TABLE IF EXISTS items;
      CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT UNIQUE, price REAL, data BLOB, tags TEXT);`);
    const r1 = await db.runAsync('INSERT INTO items (name, price, data) VALUES (?, ?, ?)', 'apple', 1.5, new Uint8Array([1, 2, 255]));
    const r2 = await db.runAsync('INSERT INTO items (name, price, tags) VALUES ($name, $price, json($tags))',
      {$name: 'pear', $price: 2, $tags: '["green","ripe"]'});
    let why = eq(r1.lastInsertRowId, 1) ?? eq(r2.lastInsertRowId, 2) ?? eq(r2.changes, 1);
    if (why) return why;
    // SQL functions the runtime adds where the TV's SQLite lacks them (all webOS before 22 for JSON)
    const f = await db.getFirstAsync(`SELECT
      json_object('a', 1, 'b', json_array(1, 'x', null)) AS obj,
      json_extract('{"a":{"b":[10,20,30]}}', '$.a.b[#-1]') AS last,
      json_set('{"a":1}', '$.c.d', 'z') AS edited,
      (SELECT json_group_array(name) FROM items) AS names,
      json_type('{"a":1.5}', '$.a') AS type,
      sqrt(16) AS root, pow(2, 10) AS power, floor(-1.5) AS low, log(100) AS lg,
      iif(1 > 2, 'yes', 'no') AS choice, concat_ws('-', 'a', NULL, 'b') AS joined,
      printf('%05.1f|%-3s|%q', 3.14159, 'ab', 'it''s') AS printed, hex(unhex('CAFE')) AS bytes,
      octet_length('héllo') AS octets, (SELECT string_agg(name, '+') FROM items) AS agg`);
    why = eq(f.obj, '{"a":1,"b":[1,"x",null]}') ?? eq(f.last, 30) ?? eq(f.edited, '{"a":1,"c":{"d":"z"}}') ??
      eq(f.names, '["apple","pear"]') ?? eq(f.type, 'real') ?? eq(f.root, 4) ?? eq(f.power, 1024) ?? eq(f.low, -2) ??
      eq(Math.abs(f.lg - 2) < 1e-9, true) ?? eq(f.choice, 'no') ?? eq(f.joined, 'a-b') ?? eq(f.printed, "003.1|ab |it''s") ??
      eq(f.bytes, 'CAFE') ?? eq(f.octets, 6) ?? eq(f.agg, 'apple+pear');
    if (why) return `functions: ${why}`;
    const apple = await db.getFirstAsync('SELECT * FROM items WHERE name = ?', ['apple']);
    why = eq(apple.data instanceof Uint8Array, true) ?? eq(Array.from(apple.data).join(','), '1,2,255') ?? eq(apple.tags, null);
    if (why) return `blob: ${why}`;
    const names = [];
    for await (const row of db.getEachAsync('SELECT name FROM items ORDER BY id')) names.push(row.name);
    why = eq(names.join(','), 'apple,pear');
    if (why) return `each: ${why}`;
    // UPSERT: SQLite 3.24 (webOS 22+); before it, the runtime prepares one that means the same as
    // INSERT OR IGNORE / INSERT OR REPLACE as that (the kv-store below sets values with one)
    why = eq((await db.runAsync("INSERT INTO items (name) VALUES ('apple') ON CONFLICT (name) DO NOTHING")).changes, 0);
    if (why) return `upsert: ${why}`;
    // a prepared statement, run many times
    const insert = await db.prepareAsync('INSERT INTO items (name, price) VALUES ($name, $price)');
    try {
      for (let i = 0; i < 100; i++) await insert.executeAsync({$name: `n${i}`, $price: i});
    } finally {
      await insert.finalizeAsync();
    }
    // a transaction that fails is rolled back
    try {
      await db.withTransactionAsync(async () => {
        await db.runAsync('DELETE FROM items WHERE id > 0'); // a bare DELETE skips the change hook (SQLite's truncate)
        await db.runAsync('INSERT INTO items (name) VALUES (?)', 'pear'); // fine: the table is empty now
        await db.runAsync('INSERT INTO items (name) VALUES (?)', 'pear'); // UNIQUE fails
      });
      return 'transaction did not throw';
    } catch (e) {
      why = eq(/UNIQUE constraint failed|is not unique/.test(e.message), true) // SQLite before 3.8.2: "column name is not unique"
         ?? eq(e.code, 'ERR_INTERNAL_SQLITE_ERROR');
      if (why) return `transaction error: ${why} (${e.message})`;
    }
    why = eq((await db.getFirstAsync('SELECT count(*) AS n FROM items')).n, 102);
    if (why) return `rollback: ${why}`;
    // the sync API
    const sync = SQLite.openDatabaseSync('test.db', {enableChangeListener: true}); // the same connection as db's
    why = eq(sync.getFirstSync('SELECT price FROM items WHERE name = ?', 'n42').price, 42) ??
      eq(sync.runSync('UPDATE items SET price = price + 1 WHERE price < 10').changes, 12);
    if (why) return `sync: ${why}`;
    // serialize to bytes, then a new in-memory database from them
    const copy = await SQLite.deserializeDatabaseAsync(await db.serializeAsync());
    why = eq((await copy.getFirstAsync('SELECT count(*) AS n FROM items')).n, 102);
    await copy.closeAsync();
    if (why) return `serialize: ${why}`;
    // no TV's SQLite has the session extension
    try {
      await db.createSessionAsync();
      return 'createSessionAsync did not throw';
    } catch (e) {
      why = eq(e.code, 'ERR_UNAVAILABLE');
      if (why) return `session: ${why}`;
    }
    // a long query runs on the database's thread: JS timers keep running, calls keep their order
    let ticks = 0, worst = 0, last = Date.now();
    const ticker = setInterval(() => { ticks++; worst = Math.max(worst, Date.now() - last); last = Date.now(); }, 20);
    const order = [];
    const t0 = Date.now();
    const long = db.getFirstAsync('SELECT sum(a.id * b.id + c.id) AS s FROM items a, items b, items c').then(() => order.push('long'));
    const short = db.getFirstAsync('SELECT 1').then(() => order.push('short'));
    await Promise.all([long, short]);
    clearInterval(ticker);
    const took = Date.now() - t0;
    console.log(`EXPO sqlite long query ${took} ms, ${ticks} timer ticks, longest gap ${worst} ms, order ${order}`);
    if (took > 300 && ticks < took / 100) return `a long query held up JS: ${ticks} ticks in ${took} ms`;
    // another connection waits for the first one's lock
    const second = await SQLite.openDatabaseAsync('test.db', {useNewConnection: true});
    await db.execAsync('BEGIN IMMEDIATE');
    const write = second.runAsync("INSERT INTO launches VALUES (0)");
    await new Promise(resolve => setTimeout(resolve, 300));
    await db.execAsync('COMMIT');
    await write;
    await second.runAsync('DELETE FROM launches WHERE n = 0');
    await second.closeAsync();
    // calls made at once with a close after them, unawaited
    const t1 = Date.now();
    const busy = await SQLite.openDatabaseAsync(':memory:');
    await busy.execAsync('CREATE TABLE t (x)');
    await Promise.all(Array.from({length: 50}, (_, i) => busy.runAsync('INSERT INTO t VALUES (?)', i)));
    why = eq(busy.getFirstSync('SELECT count(*) AS n FROM t').n, 50);
    const closing = busy.closeAsync();
    const late = await busy.execAsync('SELECT 1').then(() => 'ran', e => e.message);
    await closing;
    if (why) return `parallel: ${why}`;
    if (!/closed resource/.test(late)) return `after close: ${late}`;
    console.log(`EXPO sqlite 50 inserts at once ${Date.now() - t1} ms`);
    // the change listener's events come after the calls that made them
    await new Promise(resolve => setTimeout(resolve, 50));
    sub.remove();
    why = eq(changes.includes('insert:items:1'), true) ?? eq(changes.includes('insert:items:102'), true) ??
      eq(changes.some(c => c.startsWith('update:items')), true) ?? eq(changes.some(c => c.startsWith('delete:items')), true);
    if (why) return `changes: ${why} (${[...new Set(changes.map(c => c.replace(/\d+$/, '')))]} ${changes.slice(0, 3)} ${changes.slice(-3)})`;
    sync.closeSync();
    await db.closeAsync();
    // a database that is open cannot be deleted; a closed one can
    const temp = await SQLite.openDatabaseAsync('temp.db');
    await temp.execAsync('CREATE TABLE t (x)');
    try {
      await SQLite.deleteDatabaseAsync('temp.db');
      return 'deleted an open database';
    } catch {}
    await temp.closeAsync();
    await SQLite.deleteDatabaseAsync('temp.db');
    why = eq(new File(Paths.document, 'SQLite', 'temp.db').exists, false) ?? eq(new File(Paths.document, 'SQLite', 'test.db').exists, true);
    if (why) return `files: ${why}`;
    // the key-value store (expo-sqlite/kv-store, and localStorage's)
    await Storage.setItem('greeting', 'hi');
    Storage.setItemSync('n', '1');
    return eq(await Storage.getItem('greeting'), 'hi') ?? eq(Storage.getItemSync('n'), '1') ??
      eq((await Storage.getAllKeys()).sort().join(','), 'greeting,n');
  }],
  ['audio', async () => {
    // the next status of `player` that passes `test` (playbackStatusUpdate / playlistStatusUpdate)
    const until = (player, test, what, ms = 30000, event = 'playbackStatusUpdate') => new Promise((resolve, reject) => {
      const now = player.currentStatus;
      if (test(now)) return resolve(now);
      const timer = setTimeout(() => { sub.remove(); reject(new Error(`no ${what} in ${ms / 1000} s`)); }, ms);
      const sub = player.addListener(event, s => {
        if (s.error) { clearTimeout(timer); sub.remove(); return reject(new Error(`${what}: ${s.error}`)); }
        if (!test(s)) return;
        clearTimeout(timer);
        sub.remove();
        resolve(s);
      });
    });
    const wait = ms => new Promise(r => setTimeout(r, ms));
    const t0 = Date.now();
    const mark = what => console.log(`EXPO audio ${what} at ${((Date.now() - t0) / 1000).toFixed(1)} s`);
    await setAudioModeAsync({playsInSilentMode: true, shouldPlayInBackground: false});
    // which formats the TV's player loads (logged)
    const webos = parseInt(Device.osVersion, 10);
    const formats = {mp3: require('./assets/beep.mp3'), m4a: require('./assets/beep.m4a'),
      ...(webos >= 4 ? {wav: require('./assets/beep.wav')} : {})}; // a WAV hangs webOS 3's player
    for (const [name, source] of Object.entries(formats)) {
      const p = createAudioPlayer(source);
      const ok = await until(p, s => s.isLoaded, name, 8000).then(() => 'loaded', e => e.message);
      console.log(`EXPO audio format ${name}: ${ok} duration ${p.duration}`);
      p.remove();
    }
    // a bundled asset, played to its end
    const beep = createAudioPlayer(require('./assets/beep.m4a'), {updateInterval: 200});
    try {
      await until(beep, s => s.isLoaded, 'beep loaded');
      if (!(beep.duration > 1.8 && beep.duration < 2.3)) return `beep duration ${beep.duration}`;
      beep.play();
      await until(beep, s => s.playing, 'beep playing', 10000);
      const end = await until(beep, s => s.didJustFinish, 'beep end', 10000);
      const why = eq(end.playing, false) ?? eq(beep.playing, false);
      if (why) return `beep end: ${why}`;
    } finally {
      beep.remove();
    }
    // a remote stream (audio-only HLS stalls on webOS 3, webOS 1 has no HLS over https): volume, play, seek, pause
    const song = createAudioPlayer(webos >= 4 ? SONG : null, {updateInterval: 250});
    if (webos >= 4) try {
      mark('song load');
      await until(song, s => s.isLoaded && s.duration > 0, 'song loaded');
      mark('song loaded');
      if (!(song.duration > 1000)) return `song duration ${song.duration}`;
      song.volume = 0.5;
      song.play();
      await until(song, s => s.playing, 'song playing', 15000);
      await wait(3000);
      if (!(song.currentTime > 1.5)) return `song currentTime ${song.currentTime} after 3 s`;
      await song.seekTo(60);
      await wait(2000);
      if (!(song.playing && song.currentTime > 60.5 && song.currentTime < 66)) return `after seekTo(60): ${song.currentTime} playing ${song.playing}`;
      song.pause();
      const why = eq(song.playing, false) ?? eq(song.volume, 0.5);
      if (why) return `song: ${why}`;
      console.log(`EXPO audio song ${song.duration.toFixed(1)} s, at ${song.currentTime.toFixed(1)} s`);
    } finally {
      song.remove();
    }
    // a player dropped while it loads doesn't hold up the next
    createAudioPlayer(webos >= 4 ? SONG : require('./assets/beep.mp3')).remove();
    const after = createAudioPlayer(require('./assets/beep.m4a'));
    try {
      await until(after, s => s.isLoaded, 'loaded after a dropped player', 60000);
      mark('loaded after a dropped player');
    } finally {
      after.remove();
    }
    // a playlist of two beeps (AAC): moves on, then finishes
    const list = createAudioPlaylist({sources: [require('./assets/beep.m4a'), require('./assets/beep.m4a')], updateInterval: 200});
    try {
      const moved = new Promise(r => { const sub = list.addListener('trackChanged', e => { sub.remove(); r(e); }); });
      await until(list, s => s.isLoaded, 'playlist loaded', 30000, 'playlistStatusUpdate');
      list.play();
      const changed = await Promise.race([moved, wait(10000).then(() => null)]);
      if (!changed) return 'playlist: no trackChanged in 10 s';
      const why = eq(changed.previousIndex, 0) ?? eq(changed.currentIndex, 1) ?? eq(list.trackCount, 2);
      if (why) return `playlist: ${why}`;
      await until(list, s => s.didJustFinish, 'playlist end', 15000, 'playlistStatusUpdate');
      if (list.playing) return 'playlist still playing at its end';
    } finally {
      list.destroy();
    }
    // no microphone
    const permission = await AudioModule.getRecordingPermissionsAsync();
    if (permission.granted) return 'recording permission granted';
    try {
      await new AudioModule.AudioRecorder({}).prepareToRecordAsync();
      return 'recorder prepared';
    } catch (e) {
      return eq(e.code, 'ERR_UNAVAILABLE');
    }
  }],
  // a <Video> that goes away while it loads doesn't disturb the next (audio files: a Beanjar VM
  // plays one video a boot)
  ['drop-video', async () => {
    const beep = await Asset.fromModule(require('./assets/beep.m4a')).downloadAsync();
    const first = parseInt(Device.osVersion, 10) >= 4 ? SONG : Asset.fromModule(require('./assets/beep.mp3')).uri;
    for (const ms of [50, 300, 1000]) {
      const strays = [];
      setDropVideo({key: `first${ms}`, source: {uri: first}, muted: true, onLoad: () => strays.push('first loaded')});
      await new Promise(r => setTimeout(r, ms));
      const dropped = Date.now();
      const why = await new Promise(resolve => {
        const timer = setTimeout(() => resolve('no end in 40 s'), 40000);
        const done = r => { clearTimeout(timer); resolve(r); };
        let duration = null;
        setDropVideo({key: `next${ms}`, source: {uri: beep.localUri ?? beep.uri},
          onLoad: e => {
            duration = e.duration;
            console.log(`EXPO drop-video after ${ms} ms: next loaded ${duration} s, ${Date.now() - dropped} ms later (${strays})`);
            if (!(duration > 1.8 && duration < 2.3)) done(`next's duration ${duration}: not its own media`);
          },
          onError: e => done(`next: ${JSON.stringify(e.error)}`),
          onEnd: () => done(duration == null ? 'ended before it loaded' : null)});
      });
      setDropVideo(null);
      await new Promise(r => setTimeout(r, 1500));
      if (why) return `dropped after ${ms} ms: ${why}`;
    }
    // with no next one, the dropped media doesn't stay loaded
    let mediaId = null, gone = false;
    const sub = DeviceEventEmitter.addListener('webosMediaEvent', ({event}) => {
      if (event?.loadCompleted) mediaId = event.loadCompleted.mediaId;
    });
    setDropVideo({key: 'last', source: {uri: first}, muted: true});
    await new Promise(r => setTimeout(r, 300));
    setDropVideo(null);
    // the media server refuses a call for a player it no longer has (webOS 26 sends no unloadCompleted)
    for (let i = 0; i < 30 && !gone; i++) {
      await new Promise(r => setTimeout(r, 1000));
      if (mediaId) gone = await Luna.call('luna://com.webos.media/setVolume', {mediaId, volume: 0}).then(() => false, () => true);
    }
    sub.remove();
    console.log(`EXPO drop-video alone: loaded ${!!mediaId} gone ${gone}`);
    if (mediaId && !gone) return 'dropped media stayed loaded';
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

// remote audio: Apple's bipbop audio-only HLS rendition (AAC, 30 min)
const SONG = 'https://devstreaming-cdn.apple.com/videos/streaming/examples/bipbop_4x3/gear0/prog_index.m3u8';
const VIDEO = 'https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4';
let setDropVideo = null; // shows the 'drop-video' check's <Video>
let setProbeImage = null; // shows the 'image-data-uri' check's <Image>
let videoPlayer = null; // the 'video' check's, made by useVideoPlayer below

export const CHECK_NAMES = CHECKS.map(([name]) => name);

// {"only": "audio"}: only the checks whose name contains that text; {"check": "audio"}: that one.
// onDone({pass, all, failed: [names]}) once they have run
export default function App({launchParams, onDone}) {
  const only = typeof launchParams?.only === 'string' ? launchParams.only : '';
  const checks = CHECKS.filter(([name]) => (launchParams?.check ? name === launchParams.check : name.includes(only)));
  const [results, setResults] = useState({});
  // its media loads once a VideoView shows it: after the audio check, as TVs before webOS 5 have one player
  const [dropVideo, setDrop] = useState(null);
  setDropVideo = setDrop;
  const [probeImage, setProbe] = useState(null);
  setProbeImage = setProbe;
  const [showVideo, setShowVideo] = useState(false);
  videoPlayer = useVideoPlayer(checks.some(([name]) => name === 'video') ? VIDEO : null, player => {
    player.muted = true;
    player.addListener('statusChange', e => e.error && console.log(`EXPO video error: ${e.error.message}`));
  });
  useEffect(() => {
    let shown = true; // BACK to the menu stops after the check that runs
    const failed = [];
    (async () => {
      for (const [name, check] of checks) {
        if (!shown) return;
        if (name === 'video') setShowVideo(true);
        let why;
        try {
          why = await check();
        } catch (e) {
          why = `threw ${e?.message ?? e}`;
          console.log(`EXPO ${name} stack ${String(e?.stack).split('\n').slice(0, 6).join(' | ')}`);
        }
        if (why) failed.push(name);
        console.log(`EXPO ${name} ${why ? 'FAIL' : 'PASS'} ${why ?? ''}`);
        setResults(r => ({...r, [name]: why ?? 'ok'}));
      }
      if (!shown) return;
      const pass = checks.length - failed.length;
      console.log(`EXPO SUMMARY ${pass}/${checks.length} pass`);
      onDone?.({pass, all: checks.length, failed});
    })();
    return () => { shown = false; };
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
          {showVideo ? <VideoView player={videoPlayer} style={styles.video} contentFit="cover" /> : <View style={styles.video}>{dropVideo && <Video {...dropVideo} key={dropVideo.key} style={styles.video} />}</View>}
          {probeImage ? <RNImage {...probeImage} style={{width: 20, height: 10}} /> : null}
        </View>
      </View>
      <ScrollView style={styles.list}>
        {checks.map(([name]) => (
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
