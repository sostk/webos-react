// {"screen":"webview"}: a page in a <WebView> with a bar above it. The remote: arrows move between the
// page's links and its field, OK follows a link or opens the keyboard on the field, and at the page's
// top edge focus goes up to the bar. {"url": "..."} loads that page instead of the built-in one;
// {"page": "video"} a page with media: an MP4 with controls (OK plays and pauses it), an HLS stream with
// a poster that its own button plays, and an <audio controls>; their events shown in the bar.
import React, {useRef, useState} from 'react';
import {Pressable, Text, View} from 'react-native';
import {WebView} from 'react-native-webview';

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
  const source = params?.url ? {uri: params.url}
    : {html: params?.page === 'video' ? VIDEO_PAGE : PAGE, baseUrl: 'https://example.com/'};
  return (
    <View style={{flex: 1, backgroundColor: '#111'}}>
      <View style={{flexDirection: 'row', alignItems: 'center', padding: 16}}>
        <Button title="Back" onPress={() => web.current?.goBack()} />
        <Button title="Reload" onPress={() => web.current?.reload()} />
        <Text style={{color: '#ccc', fontSize: 22, flex: 1}} numberOfLines={1}>
          {nav.loading ? 'Loading… ' : ''}{nav.title || nav.url}{message ? `   ·   ${message}` : ''}
        </Text>
      </View>
      <WebView ref={web} source={source} containerStyle={{marginHorizontal: 16, marginBottom: 16}}
               onNavigationStateChange={setNav} onMessage={e => setMessage(e.nativeEvent.data)}
               onError={e => setMessage(`error: ${e.nativeEvent.description}`)} />
    </View>
  );
}
