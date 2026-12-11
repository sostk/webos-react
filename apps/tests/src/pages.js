// The menu's sections and their pages. A page's code loads when it is opened (load), so the menu
// starts fast and a library that cannot load breaks its own page only.
//   id      what {"test": id} launches
//   params  the page's launch parameters (launchParams)
//   fatal   meant to bring the app down: not caught by the app's error boundary
const core = () => require('./core/App').default;
const logPage = name => () => require('./core/LogPages')[name];
const screen = (id, title, about, params) => ({id, title, about, load: core, params: {screen: id, ...params}});

// a suite's checks, each a page: libraries/<check>, expo/<check>
const checkPages = (suite, load) => load().CHECK_NAMES.map(name => (
  {id: `${suite}/${name}`, title: name, load: () => load().default, params: {check: name}}));

const libraries = () => require('./libraries/App');
const expo = () => require('./expo/App');

export const SECTIONS = [
  {id: 'auto', title: 'Automatic', about: 'Suites that run and grade themselves', pages: [
    {id: 'all', title: 'Run everything', about: 'Libraries, then Expo', load: () => require('./RunAll').default},
    {id: 'libraries', title: 'All libraries', about: 'React Native libraries from npm', load: () => libraries().default},
    {id: 'expo', title: 'All Expo packages', about: 'Includes audio and video: a few minutes', load: () => expo().default},
  ]},
  {id: 'interface', title: 'Interface', about: 'Drawing, text and components: look and compare', pages: [
    {id: 'catalogue', title: 'Catalogue', about: 'Rows of cards, images, search, alerts', load: core},
    screen('components', 'Components', 'Modal, spinner, switch, shadows, gradients'),
    screen('effects', 'Effects', 'Filters, elevation, background patterns'),
    screen('blur', 'Blur', 'Blur filter, shadows by height'),
    screen('imageclip', 'Images in rounded clips', 'HTTPS and data: images, plain and clipped'),
    screen('textshadow', 'Text shadow', 'Text shadows and drop shadows'),
    screen('fonts', 'Fonts', "The app's own fonts"),
    screen('bidi', 'Right-to-left text', 'Arabic, Hebrew, mixed'),
  ]},
  {id: 'input', title: 'Remote & input', about: 'Use the remote', pages: [
    {id: 'keys', title: 'Remote keys', about: 'Every key the app receives', load: logPage('Keys')},
    screen('focus', 'Focus', 'Focus guides and where focus goes'),
    {id: 'scroll-focus', title: 'Focus while scrolling', about: 'Hold an arrow: focus must not jump', load: () => require('./core/ScrollFocusScreen').default},
    screen('input', 'Text input', 'The TV keyboard, prompts'),
    {id: 'controls', title: 'Picker and slider', about: 'Change values with the remote', load: () => require('./libraries/ControlsScreen').default},
    screen('guidance', 'Audio Guidance', "Turn the TV's Audio Guidance on first"),
  ]},
  {id: 'video', title: 'Video', about: 'Playback', pages: [
    {id: 'play', title: 'Play a video', about: 'Media keys work; BACK closes it', load: core, params: {play: true}},
    {id: 'play-steps', title: 'Video settings', about: 'Resize, volume, mute, speed: 8 s each', load: core, params: {play: true, cycle: true}},
    {id: 'drm-playready', title: 'DRM: PlayReady', about: 'Protected Smooth Streaming, Microsoft test stream', load: core, params: {play: true,
      video: 'https://test.playready.microsoft.com/smoothstreaming/SSWSS720H264PR/SuperSpeedway_720.ism/Manifest',
      drm: {type: 'playready', licenseServer: 'https://test.playready.microsoft.com/service/rightsmanager.asmx'}}},
    {id: 'drm-playready-dash', title: 'DRM: PlayReady DASH', about: 'Protected 4K DASH, Microsoft test stream', load: core, params: {play: true,
      video: 'https://test.playready.microsoft.com/media/profficialsite/tearsofsteel_4k.ism/manifest.mpd',
      drm: {type: 'playready', licenseServer: 'https://test.playready.microsoft.com/service/rightsmanager.asmx?cfg=(persist:false,sl:150)'}}},
    {id: 'drm-widevine', title: 'DRM: Widevine', about: 'Protected video, Google test stream', load: core, params: {play: true,
      video: 'https://storage.googleapis.com/wvmedia/cenc/h264/tears/tears.mpd',
      drm: {type: 'widevine', licenseServer: 'https://proxy.uat.widevine.com/proxy?provider=widevine_test'}}},
    {id: 'cinema', title: 'Open Cinema', about: 'Demo app: films with subtitles', load: () => require('./cinema/App').default},
    {id: 'showcase', title: 'Showcase', about: 'Demo app built only from libraries', load: () => require('./showcase/App').default},
  ]},
  {id: 'system', title: 'System', about: 'What the TV answers, shown live', pages: [
    {id: 'lifecycle', title: 'Lifecycle', about: 'Background, foreground, relaunch, links', load: logPage('Lifecycle')},
    {id: 'storage', title: 'Storage', about: 'AsyncStorage: saves and reads back', load: logPage('Storage')},
    {id: 'network', title: 'Network', about: 'Connection state and changes', load: logPage('Network')},
    {id: 'accessibility', title: 'Accessibility', about: "The TV's accessibility settings", load: logPage('Accessibility')},
    {id: 'memory', title: 'Memory', about: 'JavaScript heap, once a minute', load: logPage('Memory')},
    {id: 'launch', title: 'Open another app', about: "Opens the TV's Settings after 3 s", load: logPage('Launch')},
    {id: 'crash-js', title: 'Crash: JavaScript', about: 'Crashes on purpose: the error screen', load: core, params: {crash: 'js'}, fatal: true},
    {id: 'crash-render', title: 'Crash: render', about: 'Crashes on purpose: the error screen', load: core, params: {crash: 'render'}, fatal: true},
  ]},
  {id: 'libraries', title: 'Libraries', about: 'Library screens, then each check alone', pages: [
    {id: 'stack', title: 'Navigation stack', about: 'Headers and transitions', load: () => require('./libraries/StackScreen').default},
    {id: 'shared', title: 'Shared elements', about: 'A poster flies between screens', load: () => require('./libraries/SharedScreen').default},
    {id: 'layout', title: 'Layout animations', about: 'Reanimated: plays by itself, 10 s', load: () => require('./libraries/LayoutScreen').default},
    {id: 'lottie', title: 'Lottie', about: 'Animations with colour filters', load: () => require('./libraries/LottieScreen').default},
    {id: 'svg', title: 'SVG', about: 'Shapes, text, images, presses', load: () => require('./libraries/SvgScreen').default},
    {id: 'webview', title: 'WebView', about: 'A page: links, a field, the remote', load: () => require('./libraries/WebViewScreen').default},
  ], checks: () => checkPages('libraries', libraries)},
  {id: 'expo', title: 'Expo', about: 'Each Expo check alone', pages: [], checks: () => checkPages('expo', expo)},
];

/** A section's pages, its checks' included (which loads the suite). */
export const pagesOf = section =>
  [...section.pages, ...(section.checks?.() ?? [])].map(p => ({...p, section: section.id}));

export function findPage(id) {
  for (const s of SECTIONS) {
    const page = s.pages.find(p => p.id === id);
    if (page) return {...page, section: s.id};
  }
  const suite = SECTIONS.find(s => s.checks && id.startsWith(`${s.id}/`));
  return (suite && pagesOf(suite).find(p => p.id === id)) ?? null;
}
