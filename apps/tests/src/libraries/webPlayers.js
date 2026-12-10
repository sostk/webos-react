// Web players in <WebView>: the players embed sites are built from, each on a page of its own with a
// public test stream, and some real embeds. Launch {"test":"webview","page":"players"} for a menu, or
// {"test":"webview","player":"<key>"} for one. PROBE reports what the page does to the app's log
// ("[player-probe] ..."): script errors, MediaSource calls and the video elements' events.

const HLS = 'https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8';
const HLS_FMP4 = 'https://devstreaming-cdn.apple.com/videos/streaming/examples/img_bipbop_adv_example_fmp4/master.m3u8';
const DASH = 'https://dash.akamaized.net/akamai/bbb_30fps/bbb_30fps.mpd';
const CDN = 'https://cdn.jsdelivr.net/npm';

const page = (title, head, body) => `<!doctype html><html><head><meta charset="utf-8"><title>${title}</title>
<style>body{margin:0;background:#111;color:#eee;font-family:sans-serif} h1{font-size:24px;margin:12px 20px}
.box{width:960px;height:540px;margin:0 20px;background:#000}</style>${head}</head><body><h1>${title}</h1>${body}</body></html>`;

export const PLAYERS = {
  hlsjs: {title: 'hls.js (HLS by MediaSource)', html: page('hls.js', `<script src="${CDN}/hls.js@1/dist/hls.min.js"></script>`,
    `<video id="v" class="box" controls></video><script>
var v = document.getElementById('v');
if (Hls.isSupported()) { var h = new Hls(); h.on(Hls.Events.ERROR, function (e, d) { console.log('hls error ' + d.type + ' ' + d.details + (d.fatal ? ' fatal' : '')); });
  h.loadSource('${HLS}'); h.attachMedia(v); h.on(Hls.Events.MANIFEST_PARSED, function () { v.play(); }); }
else { console.log('hls.js: not supported here'); v.src = '${HLS}'; v.play(); }</script>`)},
  hlsjsFmp4: {title: 'hls.js, fMP4 renditions', html: page('hls.js fMP4', `<script src="${CDN}/hls.js@1/dist/hls.min.js"></script>`,
    `<video id="v" class="box" controls></video><script>
var v = document.getElementById('v'), h = new Hls();
h.on(Hls.Events.ERROR, function (e, d) { console.log('hls error ' + d.type + ' ' + d.details + (d.fatal ? ' fatal' : '')); });
h.loadSource('${HLS_FMP4}'); h.attachMedia(v); h.on(Hls.Events.MANIFEST_PARSED, function () { v.play(); });</script>`)},
  videojs: {title: 'Video.js (its own HLS, VHS)', html: page('Video.js', `<link href="${CDN}/video.js@8/dist/video-js.min.css" rel="stylesheet"><script src="${CDN}/video.js@8/dist/video.min.js"></script>`,
    `<video id="v" class="video-js box" controls></video><script>
var p = videojs('v', {autoplay: true, muted: false, width: 960, height: 540});
p.on('error', function () { console.log('videojs error ' + JSON.stringify(p.error())); });
p.src({src: '${HLS}', type: 'application/x-mpegURL'});</script>`)},
  plyr: {title: 'Plyr with hls.js', html: page('Plyr', `<link href="${CDN}/plyr@3/dist/plyr.css" rel="stylesheet"><script src="${CDN}/plyr@3/dist/plyr.polyfilled.min.js"></script><script src="${CDN}/hls.js@1/dist/hls.min.js"></script>`,
    `<div class="box"><video id="v" controls crossorigin playsinline></video></div><script>
var v = document.getElementById('v'), h = new Hls(); h.loadSource('${HLS}'); h.attachMedia(v);
var p = new Plyr(v, {autoplay: true}); h.on(Hls.Events.MANIFEST_PARSED, function () { p.play(); });</script>`)},
  artplayer: {title: 'ArtPlayer with hls.js', html: page('ArtPlayer', `<script src="${CDN}/hls.js@1/dist/hls.min.js"></script><script src="${CDN}/artplayer@5/dist/artplayer.js"></script>`,
    `<div id="art" class="box"></div><script>
var art = new Artplayer({container: '#art', url: '${HLS}', type: 'm3u8', autoplay: true, setting: true, playbackRate: true, fullscreen: true,
  customType: {m3u8: function (video, url) { var h = new Hls(); h.loadSource(url); h.attachMedia(video); }}});
art.on('error', function (e) { console.log('artplayer error ' + e); }); art.on('ready', function () { art.play(); });</script>`)},
  dashjs: {title: 'dash.js (DASH by MediaSource)', html: page('dash.js', `<script src="${CDN}/dashjs@4/dist/dash.all.min.js"></script>`,
    `<video id="v" class="box" controls></video><script>
var p = dashjs.MediaPlayer().create(); p.on('error', function (e) { console.log('dashjs error ' + JSON.stringify(e.error || e)); });
p.initialize(document.getElementById('v'), '${DASH}', true);</script>`)},
  shaka: {title: 'Shaka Player (DASH)', html: page('Shaka', `<script src="${CDN}/shaka-player@4/dist/shaka-player.compiled.js"></script>`,
    `<video id="v" class="box" controls autoplay></video><script>
shaka.polyfill.installAll();
if (!shaka.Player.isBrowserSupported()) console.log('shaka: browser not supported');
else { var p = new shaka.Player(); p.attach(document.getElementById('v')).then(function () { return p.load('${DASH}'); })
  .then(function () { console.log('shaka loaded'); }, function (e) { console.log('shaka error ' + e.code + ' ' + e.message); }); }</script>`)},
  // a player two iframes down, as embed sites nest theirs
  iframes: {title: 'Nested iframes (hls.js inside two frames)', html: page('Nested iframes', '',
    `<iframe class="box" style="border:0" srcdoc="${`<body style='margin:0;background:#222'><iframe style='border:0;width:100%;height:100%' allow='autoplay; fullscreen' srcdoc='<body style=&quot;margin:0&quot;><video id=v style=&quot;width:100%;height:100%&quot; controls></video><script src=&quot;${CDN}/hls.js@1/dist/hls.min.js&quot;></script><script>var v=document.getElementById(&quot;v&quot;),h=new Hls();h.loadSource(&quot;${HLS}&quot;);h.attachMedia(v);h.on(Hls.Events.MANIFEST_PARSED,function(){v.play()});</script>'></iframe></body>`}" allow="autoplay; fullscreen"></iframe>`)},
  // what embed pages' scripts do around the player: eval, new Function, window.open, redirects on click
  tricks: {title: 'Embed-page tricks (eval, popups, redirects)', html: page('Embed tricks', '',
    `<div class="box" id="out" style="padding:20px;font-size:20px"></div><script>
function log(s) { document.getElementById('out').innerHTML += s + '<br>'; console.log('tricks ' + s); }
try { log('eval: ' + eval('(function(){return [1,2,3].map(function(x){return x*2}).join()})()')); } catch (e) { log('eval failed ' + e); }
try { log('Function: ' + new Function('a', 'b', 'return a+b')(2, 3)); } catch (e) { log('Function failed ' + e); }
try { log('atob: ' + atob('aGVsbG8=')); } catch (e) { log('atob failed ' + e); }
try { var w = window.open('https://example.com/', '_blank'); log('window.open returned ' + (w === null ? 'null' : typeof w)); } catch (e) { log('window.open threw ' + e); }
try { log('top === self: ' + (window.top === window.self)); } catch (e) { log('top threw ' + e); }
try { log('devtools check: ' + (typeof console.clear)); } catch (e) { log(e); }
try { log('crypto.getRandomValues: ' + crypto.getRandomValues(new Uint8Array(4)).length); } catch (e) { log('crypto failed ' + e); }
try { log('TextDecoder: ' + new TextDecoder().decode(new Uint8Array([104, 105]))); } catch (e) { log('TextDecoder failed ' + e); }
try { log('WebAssembly: ' + typeof WebAssembly); } catch (e) { log(e); }
try { log('Worker: ' + typeof Worker + ', localStorage: ' + typeof localStorage + ', IntersectionObserver: ' + typeof IntersectionObserver); } catch (e) { log(e); }
try { log('fetch blob: ' + typeof Blob + ' ' + typeof URL.createObjectURL); } catch (e) { log(e); }
</script>`)},
  youtube: {title: 'YouTube embed, opened directly (no referrer: Error 153 in browsers too)', url: 'https://www.youtube-nocookie.com/embed/aqz-KE-bpKQ?autoplay=1'},
  // as sites embed them: in an <iframe> on a page, which gives the embed its referrer
  youtubeFrame: {title: 'YouTube in an iframe', html: page('YouTube in an iframe', '',
    '<iframe class="box" style="border:0" src="https://www.youtube-nocookie.com/embed/aqz-KE-bpKQ?autoplay=1&mute=1" allow="autoplay; encrypted-media; fullscreen" referrerpolicy="strict-origin-when-cross-origin"></iframe>')},
  // and one more level down, in a srcdoc frame, as embed sites nest them
  youtubeSrcdoc: {title: 'YouTube in an iframe in a srcdoc frame', html: page('YouTube, nested', '',
    `<iframe class="box" style="border:0" srcdoc="<body style='margin:0'><iframe style='border:0;width:100%;height:100%' src='https://www.youtube-nocookie.com/embed/aqz-KE-bpKQ?autoplay=1&amp;mute=1' allow='autoplay; fullscreen'></iframe></body>"></iframe>`)},
  vimeoFrame: {title: 'Vimeo in an iframe', html: page('Vimeo in an iframe', '',
    '<iframe class="box" style="border:0" src="https://player.vimeo.com/video/76979871?autoplay=1&muted=1" allow="autoplay; fullscreen"></iframe>')},
  vimeo: {title: 'Vimeo embed', url: 'https://player.vimeo.com/video/76979871?autoplay=1'},
  hlsjsDemo: {title: "hls.js's own demo page", url: `https://hlsjs.video-dev.org/demo/?src=${encodeURIComponent(HLS)}`},
};

export const PLAYERS_MENU = page('Web players', '<style>a{display:block;color:#8cf;font-size:24px;margin:10px 20px}</style>',
  Object.entries(PLAYERS).map(([key, p]) => `<a href="#" onclick="ReactNativeWebView.postMessage('open ${key}');return false">${p.title}</a>`).join(''));

// Run before every page: what it does with media, posted as "probe ..." (the screen logs it)
export const PROBE = `(function () {
  if (window.__probe) return; window.__probe = 1;
  function post(s) { try { window.ReactNativeWebView.postMessage('probe ' + s); } catch (e) {} }
  window.addEventListener('error', function (e) { post('error ' + (e.message || e) + ' @' + (e.filename || '') + ':' + (e.lineno || '')); });
  window.addEventListener('unhandledrejection', function (e) { post('rejection ' + (e.reason && (e.reason.stack || e.reason.message) || e.reason)); });
  var log = console.log; console.log = function () { post('console ' + Array.prototype.join.call(arguments, ' ')); return log.apply(console, arguments); };
  var warn = console.warn; console.warn = function () { post('warn ' + Array.prototype.join.call(arguments, ' ')); return warn.apply(console, arguments); };
  var err = console.error; console.error = function () { post('console.error ' + Array.prototype.join.call(arguments, ' ')); return err.apply(console, arguments); };
  if (window.MediaSource) {
    var its = MediaSource.isTypeSupported;
    MediaSource.isTypeSupported = function (t) { var r = its.call(MediaSource, t); post('isTypeSupported ' + t + ' -> ' + r); return r; };
    var add = MediaSource.prototype.addSourceBuffer;
    MediaSource.prototype.addSourceBuffer = function (t) { post('addSourceBuffer ' + t); try { return add.call(this, t); } catch (e) { post('addSourceBuffer threw ' + e); throw e; } };
  } else post('no MediaSource');
  ['loadstart', 'loadedmetadata', 'canplay', 'playing', 'pause', 'waiting', 'seeking', 'seeked', 'ended', 'error', 'stalled'].forEach(function (type) {
    document.addEventListener(type, function (e) {
      var v = e.target; post('video ' + type + ' t=' + (v.currentTime || 0).toFixed(1) + ' d=' + (v.duration || 0).toFixed(1) +
        (type === 'error' && v.error ? ' code=' + v.error.code + ' ' + (v.error.message || '') : ''));
    }, true);
  });
  setInterval(function () {
    var vs = document.getElementsByTagName('video');
    for (var i = 0; i < vs.length; i++) if (!vs[i].paused) post('state t=' + vs[i].currentTime.toFixed(1) + ' ' + (vs[i].videoWidth || 0) + 'x' + (vs[i].videoHeight || 0));
  }, 5000);
})(); true;`;
