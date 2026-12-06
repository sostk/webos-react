// Expo's smaller native modules on webOS, answered from the TV (react-native-webos's
// PlatformConstants, Intl from the TV's ICU) and the runtime. Each is made when an Expo package
// first asks for it (index.js); Expo's own JS for the package runs on top.
import {DevSettings, Linking, Platform, TurboModuleRegistry} from 'react-native';
import {urlFromLaunchParams} from '../../Libraries/Linking/NativeLinkingManager.webos';
import {activateKeepAwake, deactivateKeepAwake} from '../../keepAwake';
import * as Localize from '../react-native-localize';
import {download, fs, NativeFS, directories, toPath, toUri, unavailable} from './common';

const C = Platform.constants ?? {};
const NativeApp = TurboModuleRegistry.get('WebOSApp');
const base = () => globalThis.expo.NativeModule;
const makeModule = (name, members) => {
  const m = new (base())();
  m.__expo_module_name__ = name;
  return Object.assign(m, members);
};

// the app's config (app.json "expo"), written into the package by the CLI as app.config
function appConfig() {
  try {
    const path = `${toPath(directories.bundle)}/app.config`;
    if (NativeFS?.info(path).exists) return NativeFS.readText(path);
  } catch {}
  return null;
}

export const ExponentConstants = () => makeModule('ExponentConstants', {
  appOwnership: null,
  executionEnvironment: 'bare',
  debugMode: __DEV__,
  isDevice: true,
  deviceName: C.model ? `LG ${C.model}` : 'LG webOS TV',
  sessionId: globalThis.crypto?.randomUUID?.() ?? '',
  statusBarHeight: 0,
  systemFonts: [],
  platform: {webos: {osVersion: C.osVersion ?? null, model: C.model ?? null}},
  manifest: appConfig(),
  async getWebViewUserAgentAsync() { return null; },
});

// expo-font: register font files with the runtime's text engine under their family names
const fonts = new Set();
export const ExpoFontLoader = () => makeModule('ExpoFontLoader', {
  async loadAsync(family, uri) {
    if (!uri) throw new Error(`expo-font: no file for '${family}'`);
    if (!NativeApp?.registerFont(family, toPath(uri))) throw new Error(`expo-font: '${family}' (${uri}) could not be loaded`);
    fonts.add(family);
  },
  // one family's faces: the regular one, else the first (the text engine picks weights itself)
  async loadFontFamilyAsync(family, faces) {
    const face = faces.find(f => (f.weight ?? 400) == 400 && (f.style ?? 'normal') === 'normal') ?? faces[0];
    if (face) await this.loadAsync(family, face.uri ?? face.localUri);
  },
  getLoadedFonts: () => [...fonts],
  isLoaded: family => fonts.has(family),
  async unloadAsync() {},
  async unloadAllAsync() {},
});

// expo-asset: a local file for an asset. The app's own assets are files already; a URL (Metro in
// a dev build, the web) is downloaded into the cache once.
export const ExpoAsset = () => makeModule('ExpoAsset', {
  async downloadAsync(url, hash, type) {
    if (!/^https?:/i.test(url)) return toUri(toPath(url));
    const name = `ExponentAsset-${hash ?? url.replace(/[^A-Za-z0-9]/g, '').slice(-40)}${type ? `.${type}` : ''}`;
    const path = `${toPath(directories.cache)}/${name}`;
    if (!fs().info(path).exists) {
      const r = await download(url, `${path}.part`);
      if (r.status < 200 || r.status >= 300) throw new Error(`Downloading ${url} failed: HTTP ${r.status}`);
      fs().move(`${path}.part`, path);
    }
    return toUri(path);
  },
});

export const ExpoKeepAwake = () => makeModule('ExpoKeepAwake', {
  async activate(tag) { activateKeepAwake(tag); },
  async deactivate(tag) { deactivateKeepAwake(tag); },
  async isAvailableAsync() { return true; },
  addListenerForTag() { return {remove() {}}; }, // the TV doesn't release a request by itself
});

// expo-localization from the TV's language, format and region settings
const currencySymbol = (tag, code) => {
  try {
    return new Intl.NumberFormat(tag, {style: 'currency', currency: code}).formatToParts(1).find(p => p.type === 'currency')?.value ?? code;
  } catch {
    return code;
  }
};
export const ExpoLocalization = () => makeModule('ExpoLocalization', {
  getLocales() {
    const country = Localize.getCountry();
    const currencyCode = Localize.getCurrencies()[0] ?? null;
    const {decimalSeparator, groupingSeparator} = Localize.getNumberFormatSettings();
    const measurementSystem = Localize.usesMetricSystem() ? 'metric' : country === 'GB' ? 'uk' : 'us';
    return Localize.getLocales().map(l => ({
      languageTag: l.languageTag,
      languageCode: l.languageCode,
      languageScriptCode: l.scriptCode ?? null,
      regionCode: l.countryCode ?? country,
      languageRegionCode: l.countryCode ?? null,
      currencyCode,
      currencySymbol: currencyCode && currencySymbol(l.languageTag, currencyCode),
      languageCurrencyCode: currencyCode,
      languageCurrencySymbol: currencyCode && currencySymbol(l.languageTag, currencyCode),
      decimalSeparator,
      digitGroupingSeparator: groupingSeparator,
      textDirection: l.isRTL ? 'rtl' : 'ltr',
      measurementSystem,
      temperatureUnit: Localize.getTemperatureUnit(),
    }));
  },
  getCalendars() {
    let firstWeekday = 1; // Sunday (Expo: 1-7)
    try {
      const info = new Intl.Locale(Localize.getLocales()[0]?.languageTag ?? 'en-US').weekInfo;
      if (info?.firstDay) firstWeekday = (info.firstDay % 7) + 1;
    } catch {}
    return [{calendar: 'gregory', uses24hourClock: Localize.uses24HourClock(), firstWeekday, timeZone: Localize.getTimeZone()}];
  },
});

// expo-device: the TV
const bytes = s => {
  const m = /([\d.]+)\s*([KMGT]?)B/i.exec(s ?? '');
  return m ? Math.round(parseFloat(m[1]) * 1024 ** ' KMGT'.indexOf(m[2].toUpperCase() || ' ')) : null;
};
// the memory the system has (MemTotal, as Android reports), else the TV's rated RAM ("3 GB")
const totalMemory = () => {
  try {
    const kb = /MemTotal:\s+(\d+)/.exec(fs().readText('/proc/meminfo'))?.[1];
    if (kb) return Number(kb) * 1024;
  } catch {}
  return bytes(C.ramSize);
};
export const ExpoDevice = () => makeModule('ExpoDevice', {
  isDevice: true,
  brand: 'LG',
  manufacturer: 'LG Electronics',
  modelName: C.model || null,
  modelId: C.board || null,
  designName: null,
  productName: C.board || null,
  deviceYearClass: null,
  totalMemory: totalMemory(),
  supportedCpuArchitectures: null,
  osName: 'webOS',
  osVersion: C.osVersion || null,
  osBuildId: C.buildId || null,
  osInternalBuildId: C.firmwareVersion || null,
  osBuildFingerprint: null,
  platformApiLevel: null,
  deviceName: C.model ? `LG ${C.model}` : null,
  deviceType: 4, // DeviceType.TV
  async getDeviceTypeAsync() { return 4; },
  async getUptimeAsync() {
    try { return Math.round(parseFloat(fs().readText('/proc/uptime')) * 1000); } catch { return 0; }
  },
  async getMaxMemoryAsync() { return totalMemory() ?? Number.MAX_SAFE_INTEGER; },
  async isRootedExperimentalAsync() { return false; },
  async isSideLoadingEnabledAsync() { return false; },
  async getPlatformFeaturesAsync() { return []; },
  async hasPlatformFeatureAsync() { return false; },
});

// expo-application: this app (appinfo.json)
const installTime = () => {
  try { return new Date(fs().info(toPath(directories.bundle)).modificationTime * 1000); } catch { return null; }
};
export const ExpoApplication = () => makeModule('ExpoApplication', {
  applicationName: C.appTitle || null,
  applicationId: C.appId || null,
  nativeApplicationVersion: C.appVersion || null,
  nativeBuildVersion: C.appVersion || null,
  androidId: null,
  async getInstallationTimeAsync() { return installTime(); },
  async getLastUpdateTimeAsync() { return installTime(); },
  async getInstallReferrerAsync() { throw unavailable('ExpoApplication', 'getInstallReferrerAsync'); },
  async getIosIdForVendorAsync() { return null; },
  async getApplicationReleaseTypeAsync() { return 0; }, // UNKNOWN
  async getStoreEnvironmentAsync() { return null; },
  async getPushNotificationServiceEnvironmentAsync() { return null; },
});

// expo-haptics: a TV doesn't vibrate
export const ExpoHaptics = () => makeModule('ExpoHaptics', {
  async impactAsync() {},
  async notificationAsync() {},
  async selectionAsync() {},
  async performHapticsAsync() {},
});

// expo-screen-orientation: a TV is landscape; a lock is kept (and reported) but changes nothing
let orientationLock = 0; // OrientationLock.DEFAULT
export const ExpoScreenOrientation = () => makeModule('ExpoScreenOrientation', {
  async lockAsync(lock) { orientationLock = lock; },
  async lockPlatformAsync() {},
  async getOrientationLockAsync() { return orientationLock; },
  async getPlatformOrientationLockAsync() { return null; },
  async getOrientationAsync() { return 3; }, // Orientation.LANDSCAPE_LEFT
  async supportsOrientationLockAsync() { return false; },
});

// expo-linking: the URL the app was launched with (its launch parameters' contentTarget, target or
// url, as Linking.getInitialURL), and the ones it is relaunched with ('onURLReceived')
let initialUrlCleared = false;
export const ExpoLinking = () => {
  let subscription = null;
  const m = makeModule('ExpoLinking', {
    getLinkingURL() {
      if (initialUrlCleared) return null;
      try {
        return urlFromLaunchParams(JSON.parse(NativeApp?.getLaunchParams?.() ?? '{}')) ?? null;
      } catch {
        return null;
      }
    },
    clearInitialURL() { initialUrlCleared = true; },
    startObserving(event) {
      if (event === 'onURLReceived' && !subscription) subscription = Linking.addEventListener('url', ({url}) => m.emit('onURLReceived', {url}));
    },
    stopObserving(event) {
      if (event === 'onURLReceived') { subscription?.remove(); subscription = null; }
    },
  });
  return m;
};

// expo-web-browser: the TV's web browser app opens the page; the app doesn't hear back from it
// (no in-app browser, so no auth sessions)
export const ExpoWebBrowser = () => makeModule('ExpoWebBrowser', {
  async openBrowserAsync(url) { await Linking.openURL(url); return {type: 'opened'}; },
  dismissBrowser() { return {type: 'dismiss'}; },
  async openAuthSessionAsync() { throw unavailable('ExpoWebBrowser', 'openAuthSessionAsync'); },
  dismissAuthSession() {},
  maybeCompleteAuthSession() { return {type: 'failed', message: 'Auth sessions are not available on webos'}; },
  async warmUpAsync() { return {}; },
  async coolDownAsync() { return {}; },
  async mayInitWithUrlAsync() { return {}; },
  async getCustomTabsSupportingBrowsersAsync() {
    return {browserPackages: [], defaultBrowserPackage: null, servicePackages: [], preferredBrowserPackage: null};
  },
});

// expo-system-ui: the root background colour is kept (the app paints its own views). It comes
// as processColor's 0xAARRGGBB and goes back as '#RRGGBB' ('#RRGGBBAA' if not opaque), as on Android.
let systemBackground = null;
const hex = n => n.toString(16).padStart(2, '0').toUpperCase();
export const ExpoSystemUI = () => makeModule('ExpoSystemUI', {
  async getBackgroundColorAsync() {
    if (typeof systemBackground !== 'number') return systemBackground;
    const c = systemBackground >>> 0, a = c >>> 24;
    return `#${hex((c >> 16) & 255)}${hex((c >> 8) & 255)}${hex(c & 255)}${a === 255 ? '' : hex(a)}`;
  },
  async setBackgroundColorAsync(color) { systemBackground = color ?? null; },
});

// expo-splash-screen: the runtime shows the app's first frame directly (no splash to hold or hide)
export const ExpoSplashScreen = () => makeModule('ExpoSplashScreen', {
  hide() {},
  async hideAsync() {},
  async preventAutoHideAsync() { return false; },
  setOptions() {},
});

// expo's reloadAppAsync: the runtime reloads only from Metro (a dev build)
export async function reloadAppAsync() {
  if (__DEV__ && DevSettings?.reload) DevSettings.reload();
  else throw unavailable('expo', 'reloadAppAsync (release build)');
}
