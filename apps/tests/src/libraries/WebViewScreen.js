// {"screen":"webview"}: a page in a <WebView> with a bar above it. The remote: arrows move between the
// page's links and its field, OK follows a link or opens the keyboard on the field, and at the page's
// top edge focus goes up to the bar. {"url": "..."} loads that page instead of the built-in one;
// {"page": "video"} a page with media: an MP4 with controls (OK plays and pauses it), an HLS stream with
// a poster that its own button plays, and an <audio controls>; their events shown in the bar.
// {"page": "players"}: web players (webPlayers.js), a menu of them; {"player": key} opens one.
import React, {useRef, useState} from 'react';
import {Pressable, Text, View} from 'react-native';
import {WebView} from 'react-native-webview';
import {PLAYERS, PLAYERS_MENU, PROBE} from './webPlayers';

const PAGE = `<!doctype html><html><head><title>WebView test</title>
<style>
  body { font-family: sans-serif; margin: 24px 40px; background: #f4f1ea; color: #222; }
  h1 { color: #b34700; margin: 0 0 12px; }
  a { color: #0645ad; margin-right: 24px; }
  .box { background: #fff; border: 2px solid #ccc; border-radius: 8px; padding: 12px 16px; margin: 16px 0; }
  input { font-size: 18px; padding: 4px 8px; width: 320px; }
  img { border-radius: 6px; }
</style></head><body>
<h1>Lightwebview on webOS</h1>
<p>Links: <a href="#two">to section two</a><a href="https://example.com/">example.com</a>
  <a href="https://en.wikipedia.org/wiki/WebOS">Wikipedia: webOS</a></p>
<div class="box"><form onsubmit="event.preventDefault(); ReactNativeWebView.postMessage('typed ' + this.q.value); document.getElementById('out').textContent = 'You typed: ' + this.q.value;">
  <input name="q" placeholder="Type here, then Enter"> <button>Send</button></form>
  <p id="out"></p></div>
<div class="box"><img width="160" height="90" alt="a picture"
  src="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='160' height='90'%3E%3Crect width='160' height='90' fill='%23268bd2'/%3E%3Ccircle cx='80' cy='45' r='30' fill='%23fdf6e3'/%3E%3C/svg%3E">
  <p>Text in a box with a picture; the page is 1280 CSS pixels wide on a full-screen view.</p></div>
${Array.from({length: 12}, (_, i) => `<p>Paragraph ${i + 1}: arrows past the last link scroll the page.</p>`).join('')}
<h2 id="two">Section two</h2><p><a href="#">back to the top</a></p>
</body></html>`;

// MediaSource, as a page's own player feeds it: DASH segments (H.264 and AAC, 4 s each) fetched and
// appended to a video and an audio SourceBuffer; then a seek ahead (needs @react-native-webos/direct-player)
const MSE_PAGE = `<!doctype html><html><head><title>MediaSource in a page</title>
<style>
  body { font-family: sans-serif; margin: 20px 40px; background: #1d2330; color: #eee; }
  video { width: 960px; height: 540px; background: #000; display: block; }
  #out { font-size: 18px; margin-top: 10px; }
</style></head><body>
<h1>MediaSource in a page</h1>
<video id="v" controls></video><div id="out"></div>
<script>
var base = 'https://dash.akamaized.net/akamai/bbb_30fps/';
var reps = [['bbb_30fps_640x360_800k/bbb_30fps_640x360_800k_', '.m4v', 'video/mp4; codecs="avc1.64001e"'],
            ['bbb_a64k/bbb_a64k_', '.m4a', 'audio/mp4; codecs="mp4a.40.5"']];
var out = document.getElementById('out'), v = document.getElementById('v'), seeked = false;
function log(s) { out.textContent += s + ' | '; window.ReactNativeWebView.postMessage('mse ' + s); }
function ranges(r) { var a = []; for (var i = 0; i < r.length; i++) a.push(r.start(i).toFixed(1) + '-' + r.end(i).toFixed(1)); return a.join(','); }
log('supported ' + reps.map(function (r) { return MediaSource.isTypeSupported(r[2]); }).join(','));
var ms = new MediaSource();
v.src = URL.createObjectURL(ms);
ms.addEventListener('sourceopen', function () {
  var sbs = reps.map(function (r) { return ms.addSourceBuffer(r[2]); });
  function append(sb, buf) { return new Promise(function (res) { sb.addEventListener('updateend', res, {once: true}); sb.appendBuffer(buf); }); }
  function get(rep, n) { return fetch(base + reps[rep][0] + n + reps[rep][1]).then(function (r) { return r.arrayBuffer(); }); }
  var chain = Promise.resolve();
  for (var n = 0; n <= 6; n++) [0, 1].forEach(function (rep) {
    var k = n;
    chain = chain.then(function () { return get(rep, k); }).then(function (b) { return append(sbs[rep], b); })
      .then(function () { if (k === 1 && rep === 1) v.play(); });
  });
  chain.then(function () {
    log('buffered ' + ranges(sbs[0].buffered) + ' / ' + ranges(sbs[1].buffered));
    ms.endOfStream();
  }, function (e) { log('failed ' + e); });
});
v.addEventListener('playing', function () { log('playing'); });
v.addEventListener('timeupdate', function () {
  if (!seeked && v.currentTime >= 6) { seeked = true; log('at 6s, seeking to 16'); v.currentTime = 16; }
});
v.addEventListener('seeked', function () { log('seeked to ' + Math.floor(v.currentTime)); });
v.addEventListener('ended', function () { log('ended at ' + v.currentTime.toFixed(1)); });
v.addEventListener('error', function () { log('error ' + (v.error && v.error.message)); });
</script></body></html>`;

const VIDEO_PAGE = `<!doctype html><html><head><title>Video in a page</title>
<style>
  body { font-family: sans-serif; margin: 20px 40px; background: #1d2330; color: #eee; }
  h1 { margin: 0 0 12px; font-size: 28px; }
  .row { display: flex; gap: 32px; }
  video { width: 540px; height: 304px; background: #000; display: block; }
  button { font-size: 18px; padding: 6px 14px; margin-top: 8px; }
  p { margin: 6px 0; }
</style></head><body>
<h1>Video in a page</h1>
<div class="row">
  <div><video id="mp4" controls src="https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4"></video>
    <p>MP4 with controls: OK plays and pauses it. <span id="s1"></span></p></div>
  <div><video id="hls" src="https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8"
    poster="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='160' height='90'%3E%3Crect width='160' height='90' fill='%23264653'/%3E%3Ctext x='80' y='52' font-size='16' text-anchor='middle' fill='%23e9c46a'%3EHLS poster%3C/text%3E%3C/svg%3E"></video>
    <button id="go">Play HLS</button> <span id="s2"></span></div>
</div>
<p><audio controls src="https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4"></audio></p>
<script>
  const hls = document.getElementById('hls');
  document.getElementById('go').onclick = () => { if (hls.paused) hls.play(); else hls.pause(); };
  for (const [v, out] of [[document.getElementById('mp4'), 's1'], [hls, 's2']]) {
    let last = '';
    const show = (t) => {
      const text = v.id + ' ' + t + ' ' + v.currentTime.toFixed(1) + '/' + (isFinite(v.duration) ? v.duration.toFixed(0) : '?') +
        ' ' + v.videoWidth + 'x' + v.videoHeight;
      document.getElementById(out).textContent = text;
      if (t !== 'timeupdate' || text.split(' ')[2] !== last) ReactNativeWebView.postMessage(text);
      last = text.split(' ')[2];
    };
    for (const t of ['loadedmetadata', 'playing', 'pause', 'waiting', 'ended', 'error', 'seeked']) v.addEventListener(t, () => show(t));
    v.addEventListener('timeupdate', () => show('timeupdate'));
  }
</script>
</body></html>`;

function Button({title, onPress}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable onPress={onPress} onFocus={() => setFocused(true)} onBlur={() => setFocused(false)}
               style={{paddingHorizontal: 24, paddingVertical: 10, marginRight: 16, borderRadius: 8,
                       backgroundColor: focused ? '#fff' : '#333'}}>
      <Text style={{color: focused ? '#000' : '#fff', fontSize: 24}}>{title}</Text>
    </Pressable>
  );
}

export default function WebViewScreen({launchParams: params}) {
  const web = useRef(null);
  const [nav, setNav] = useState({url: '', title: '', loading: true, canGoBack: false});
  const [message, setMessage] = useState('');
  // {"player": key} or the players menu (webPlayers.js): a page with the probe in it
  const [player, setPlayer] = useState(params?.player ?? null);
  const players = player !== null || params?.page === 'players';
  const entry = player !== null ? PLAYERS[player] : null;
  const source = entry ? (entry.url ? {uri: entry.url} : {html: entry.html, baseUrl: 'https://players.test/'})
    : params?.page === 'players' ? {html: PLAYERS_MENU, baseUrl: 'https://players.test/'}
    : params?.url ? {uri: params.url}
    : {html: params?.page === 'video' ? VIDEO_PAGE : params?.page === 'mse' ? MSE_PAGE : PAGE, baseUrl: 'https://example.com/'};
  const onMessage = e => {
    const data = e.nativeEvent.data;
    if (players && data.startsWith('open ')) return setPlayer(data.slice(5));
    if (players && data.startsWith('probe ')) {
      console.log('[player-probe]', player ?? 'menu', data.slice(6));
      if (/^(error|rejection|video (playing|error)|addSourceBuffer threw)/.test(data.slice(6))) setMessage(data.slice(6));
      return;
    }
    setMessage(data);
  };
  return (
    <View style={{flex: 1, backgroundColor: '#111'}}>
      <View style={{flexDirection: 'row', alignItems: 'center', padding: 16}}>
        <Button title="Back" onPress={() => (player !== null && params?.page === 'players' ? setPlayer(null) : web.current?.goBack())} />
        <Button title="Reload" onPress={() => web.current?.reload()} />
        <Text style={{color: '#ccc', fontSize: 22, flex: 1}} numberOfLines={1}>
          {nav.loading ? 'Loading… ' : ''}{nav.title || nav.url}{message ? `   ·   ${message}` : ''}
        </Text>
      </View>
      <WebView ref={web} key={player ?? 'page'} source={source} containerStyle={{marginHorizontal: 16, marginBottom: 16}}
               injectedJavaScriptBeforeContentLoaded={players ? PROBE : undefined}
               onNavigationStateChange={setNav} onMessage={onMessage}
               onError={e => setMessage(`error: ${e.nativeEvent.description}`)} />
    </View>
  );
}
