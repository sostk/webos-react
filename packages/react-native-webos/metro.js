/**
 * Metro support for the `webos` platform.
 *
 *   // metro.config.js
 *   const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
 *   const {withWebOS} = require('react-native-webos-core/metro');
 *   module.exports = withWebOS(mergeConfig(getDefaultConfig(__dirname), {}));
 *
 * React Native splits a few modules per platform (Foo.android.js / Foo.ios.js, with a type-only
 * Foo.js shim). This package mirrors react-native's layout with webOS variants:
 * react-native-webos/Libraries/.../Foo.webos.js stands for react-native/Libraries/.../Foo.js when
 * bundling for `--platform webos`. A variant is written as if it sat next to the module it
 * replaces: its relative imports resolve inside react-native, so RN is neither forked nor copied.
 * A variant that imports its own module (Pressable.webos.js: `import Pressable from './Pressable'`)
 * gets react-native's, to wrap it.
 *
 * Community libraries whose native side is iOS / Android only are swapped, by exact package name,
 * for webOS implementations of the same API in compat/ (react-native-device-info answered from
 * the TV, gradients drawn by the runtime, ...). An app that brings its own takes a library out:
 *   withWebOS(config, {compat: {exclude: ['react-native-video']}})   // or {compat: false}
 */
const fs = require('fs');
const path = require('path');

const PKG = fs.realpathSync(__dirname);
const MIRRORED = ['Libraries', 'src'].map(d => path.join(PKG, d) + path.sep);

// react-native/<rel>.js -> react-native-webos/<rel>.webos.js, if this package has one
function variantFor(rnDir, absTarget) {
  const rel = path.relative(rnDir, absTarget);
  if (rel.startsWith('..') || path.isAbsolute(rel)) return null;
  const candidate = path.join(PKG, rel.replace(/\.js$/, '') + '.webos.js');
  return MIRRORED.some(d => candidate.startsWith(d)) && fs.existsSync(candidate) ? candidate : null;
}
// package name -> compat/<file>: webOS implementations of libraries with iOS / Android native code
const COMPAT = {
  'react-native-device-info': 'react-native-device-info.js',
  'react-native-localize': 'react-native-localize.js',
  'react-native-safe-area-context': 'react-native-safe-area-context.js',
  'react-native-linear-gradient': 'react-native-linear-gradient.js',
  'expo-linear-gradient': 'expo-linear-gradient.js',
  // Expo's views (its other packages run their own JS over compat/expo-modules: COMPAT_FILES)
  'expo-image': 'expo-image.js',
  'expo-blur': 'blur.js',
  '@react-native-community/blur': 'blur.js',
  'react-native-video': 'react-native-video.js',
  '@react-native-picker/picker': 'picker.js',
  '@react-native-community/slider': 'slider.js',
  'react-native-svg': 'react-native-svg.js',
  'react-native-udp': 'react-native-udp.js',
  'react-native-gesture-handler': 'react-native-gesture-handler.js',
  'react-native-gesture-handler/ReanimatedSwipeable': 'ReanimatedSwipeable.js',
  'react-native-gesture-handler/ReanimatedDrawerLayout': 'ReanimatedDrawerLayout.js',
  // on the JS thread, without the worklet runtime (not worth its memory on a TV)
  'react-native-reanimated': 'react-native-reanimated.js',
  'react-native-worklets': 'react-native-worklets.js',
};

// package -> the webOS package that stands in for it, used when the app installs that one
// ('react-native-webview' need not be installed: imports of it get @react-native-webos/webview)
const COMPAT_PACKAGES = {
  'react-native-webview': '@react-native-webos/webview',
};

// library file -> compat/<file>: for a library's internal modules (imported by relative path,
// so not reachable by package name). Matched on the resolved path: the TypeScript sources that a
// package's "react-native" field points Metro to (src/), or a build (lib/module, lib/commonjs).
const COMPAT_FILES = [
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]fabric[\\/]ScreenStackNativeComponent\.[jt]sx?$/, 'react-native-screens/ScreenStackNativeComponent.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]fabric[\\/]ScreenNativeComponent\.[jt]sx?$/, 'react-native-screens/ScreenNativeComponent.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]fabric[\\/]ScreenStackHeaderConfigNativeComponent\.[jt]sx?$/, 'react-native-screens/ScreenStackHeaderConfigNativeComponent.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]fabric[\\/]ScreenStackHeaderSubviewNativeComponent\.[jt]sx?$/, 'react-native-screens/ScreenStackHeaderSubviewNativeComponent.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]fabric[\\/]Screen(?:Navigation)?ContainerNativeComponent\.[jt]sx?$/, 'react-native-screens/ScreenContainerNativeComponent.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]core\.[jt]sx?$/, 'react-native-screens/core.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]utils\.[jt]sx?$/, 'react-native-screens/utils.js'],
  [/[\\/]react-native-screens[\\/](?:src|lib[\\/][^\\/]+)[\\/]fabric[\\/]SearchBarNativeComponent\.[jt]sx?$/, 'react-native-screens/SearchBarNativeComponent.js'],
  // the layout animation builders (compat/react-native-reanimated.js imports them) on the compat
  [/[\\/]react-native-reanimated[\\/]lib[\\/]module[\\/]animation[\\/]index\.js$/, 'react-native-reanimated/animation.js'],
  [/[\\/]react-native-reanimated[\\/]lib[\\/]module[\\/]animation[\\/]util(?:\.native)?\.js$/, 'react-native-reanimated/util.js'],
  [/[\\/]react-native-reanimated[\\/]lib[\\/]module[\\/]commonTypes\.js$/, 'react-native-reanimated/commonTypes.js'],
  [/[\\/]react-native-reanimated[\\/]lib[\\/]module[\\/]Easing\.js$/, 'react-native-reanimated/Easing.js'],
  [/[\\/]react-native-reanimated[\\/]lib[\\/]module[\\/]common[\\/]index\.js$/, 'react-native-reanimated/common.js'],
  // Expo: globalThis.expo and its modules from react-native-webos (compat/expo-modules), and React
  // Native's fetch kept as the global one
  [/[\\/]expo-modules-core[\\/]build[\\/]ensureNativeModulesAreInstalled(?:\.native)?\.js$/, 'expo-modules/ensureNativeModulesAreInstalled.js'],
  [/[\\/]expo[\\/]build[\\/]winter[\\/]runtime(?:\.native)?\.js$/, 'expo-modules/winter-runtime.js'],
  [/[\\/]expo[\\/]build[\\/]utils[\\/]getBundleUrl(?:\.native)?\.js$/, 'expo-modules/getBundleUrl.js'],
  // expo-router's NativeTabs: a TV tab bar
  [/[\\/]expo-router[\\/]build[\\/]native-tabs[\\/]NativeTabsView(?:\.native)?\.js$/, 'expo-router/NativeTabsView.js'],
  [/[\\/]expo-video[\\/]build[\\/]VideoView(?:\.native)?\.js$/, 'expo-video/VideoView.js'],
];

// Files a library has only for iOS and Android (no plain or .native one): an import of one, by
// its path without the extension, resolves here instead of failing.
const MISSING_FILES = [
  [/[\\/]react-native-screens[\\/]src[\\/]components[\\/]gamma[\\/]stack[\\/]header[\\/]StackHeaderConfig$/, 'react-native-screens/StackHeaderConfig.js'],
];

const isVariant = file => file.endsWith('.webos.js') && MIRRORED.some(d => file.startsWith(d));

// An Expo app's .env files (EXPO_PUBLIC_* variables), loaded as Expo's own Metro config does,
// when the app has Expo (@expo/env). EXPO_NO_DOTENV=1 skips it. babel-preset-expo inlines them in
// a release bundle; a development one reads them from expo/virtual/env, which Expo's bundler
// fills in: here a generated module with their values (the path returned).
function loadExpoEnv(projectRoot) {
  let env;
  try {
    env = require(require.resolve('@expo/env', {paths: [projectRoot]}));
  } catch {
    return null;
  }
  if (!process.env.EXPO_NO_DOTENV) env.load(projectRoot, {silent: true});
  const values = Object.fromEntries(Object.entries(process.env).filter(([k]) => k.startsWith('EXPO_PUBLIC_')));
  const file = path.join(projectRoot, 'node_modules', '.cache', 'react-native-webos', 'expo-env.js');
  const source = `// generated by react-native-webos/metro from the app's .env files\nexport const env = ${JSON.stringify(values, null, 2)};\n`;
  fs.mkdirSync(path.dirname(file), {recursive: true});
  if (!fs.existsSync(file) || fs.readFileSync(file, 'utf8') !== source) fs.writeFileSync(file, source);
  return file;
}

// tsconfig.json (or jsconfig.json) "paths" aliases, which Expo's CLI resolves in Expo apps
// (experiments.tsconfigPaths, on unless false): [[prefix, suffix, [targets with '*']], ...],
// the longest prefix first
function readJsonc(file) {
  const text = fs.readFileSync(file, 'utf8');
  try {
    return JSON.parse(text);
  } catch {
    // comments and trailing commas (outside strings)
    const stripped = text.replace(/("(?:\\.|[^"\\])*")|\/\/[^\n]*|\/\*[\s\S]*?\*\//g, (m, str) => str ?? '')
      .replace(/,(\s*[}\]])/g, '$1');
    return JSON.parse(stripped);
  }
}
function tsconfigPaths(projectRoot) {
  try {
    const app = JSON.parse(fs.readFileSync(path.join(projectRoot, 'app.json'), 'utf8'));
    if ((app.expo ?? app).experiments?.tsconfigPaths === false) return [];
  } catch {}
  for (const name of ['tsconfig.json', 'jsconfig.json']) {
    const file = path.join(projectRoot, name);
    if (!fs.existsSync(file)) continue;
    let options;
    try {
      options = readJsonc(file).compilerOptions ?? {};
    } catch {
      return [];
    }
    const base = path.resolve(projectRoot, options.baseUrl ?? '.');
    return Object.entries(options.paths ?? {}).map(([pattern, targets]) => {
      const star = pattern.indexOf('*');
      return [star < 0 ? pattern : pattern.slice(0, star), star < 0 ? null : pattern.slice(star + 1),
        targets.map(t => path.resolve(base, t)), star < 0];
    }).sort((a, b) => b[0].length - a[0].length);
  }
  return [];
}
function aliasTargets(aliases, moduleName) {
  for (const [prefix, suffix, targets, exact] of aliases) {
    if (exact ? moduleName !== prefix : !(moduleName.startsWith(prefix) && moduleName.endsWith(suffix) &&
        moduleName.length >= prefix.length + suffix.length)) continue;
    const middle = exact ? '' : moduleName.slice(prefix.length, moduleName.length - suffix.length);
    return targets.map(t => t.replace('*', middle));
  }
  return null;
}

// expo-router's routes directory, as Expo's CLI picks it: app.json's expo.extra.router.root,
// else src/app if there is one, else app
function expoRouterRoot(projectRoot) {
  try {
    const app = JSON.parse(fs.readFileSync(path.join(projectRoot, 'app.json'), 'utf8'));
    const root = (app.expo ?? app).extra?.router?.root;
    if (root) return root;
  } catch {}
  return fs.existsSync(path.join(projectRoot, 'src', 'app')) ? path.join('src', 'app') : 'app';
}

function withWebOS(config, options = {}) {
  const exclude = new Set(options.compat === false ? Object.keys(COMPAT) : options.compat?.exclude ?? []);
  // excluding a package excludes its subpaths
  const projectRoot = config.projectRoot || process.cwd();
  const expoEnv = loadExpoEnv(projectRoot);
  const expoMetro = /[\\/]@expo[\\/]metro-config[\\/]/.test(config.transformer?.babelTransformerPath ?? '');
  const aliases = expoMetro ? tsconfigPaths(projectRoot) : [];
  // only for packages the app has installed: a library's optional require() of one it lacks
  // (try { require('react-native-reanimated') } catch) still fails as it would elsewhere
  const installed = name => {
    const parts = name.split('/');
    const pkg = parts.slice(0, name.startsWith('@') ? 2 : 1).join('/');
    for (let dir = projectRoot; ; dir = path.dirname(dir)) {
      if (fs.existsSync(path.join(dir, 'node_modules', pkg, 'package.json'))) return true;
      if (path.dirname(dir) === dir) return false;
    }
  };
  const compat = new Map(Object.entries(COMPAT).filter(([name]) => !exclude.has(name) && !exclude.has(name.split('/')[0]) && installed(name))
    .map(([name, file]) => [name, path.join(PKG, 'compat', file)]));
  // a library imported under another package's name, when the app has the webOS one installed
  for (const [name, pkg] of Object.entries(COMPAT_PACKAGES)) {
    if (exclude.has(name) || !installed(pkg)) continue;
    try {
      compat.set(name, require.resolve(pkg, {paths: [projectRoot]}));
    } catch {}
  }
  const compatFiles = options.compat === false ? [] : COMPAT_FILES
    .filter(([, file]) => !exclude.has(file.split('/')[0]))
    .map(([re, file]) => [re, path.join(PKG, 'compat', file)]);
  const rnDir = path.dirname(require.resolve('react-native/package.json', {paths: [projectRoot]}));
  const upstream = config.resolver && config.resolver.resolveRequest;
  const platforms = new Set([...(config.resolver?.platforms ?? ['ios', 'android']), 'webos']);

  function resolveRequest(context, moduleName, platform) {
    const next = upstream ?? context.resolveRequest;
    if (platform === 'webos') {
      let origin = context.originModulePath;
      const self = origin;
      // a variant's own relative imports resolve as if it lived inside react-native
      if (isVariant(origin)) {
        origin = path.join(rnDir, path.relative(PKG, origin).replace(/\.webos\.js$/, '.js'));
        context = {...context, originModulePath: origin};
      }
      let target = null;
      if (moduleName.startsWith('.') && origin.startsWith(rnDir + path.sep)) {
        target = path.resolve(path.dirname(origin), moduleName);
      } else if (moduleName.startsWith('react-native/')) {
        target = path.join(rnDir, moduleName.slice('react-native/'.length));
      }
      const variant = target && variantFor(rnDir, target);
      // a variant that imports the module it stands for gets react-native's own (to wrap it)
      if (variant && variant !== self) return {type: 'sourceFile', filePath: variant};
      const shim = compat.get(moduleName);
      if (shim) return {type: 'sourceFile', filePath: shim};
      if (expoEnv && moduleName === 'expo/virtual/env') return {type: 'sourceFile', filePath: expoEnv};
      const targets = aliases.length && !moduleName.startsWith('.') && !path.isAbsolute(moduleName) &&
        !/[\\/]node_modules[\\/]/.test(origin) ? aliasTargets(aliases, moduleName) : null;
      for (const target of targets ?? []) {
        try {
          return next(context, target, platform);
        } catch {}
      }
      let resolved;
      try {
        resolved = next(context, moduleName, platform);
      } catch (e) {
        const missing = moduleName.startsWith('.') && options.compat !== false &&
          MISSING_FILES.find(([re]) => re.test(path.resolve(path.dirname(origin), moduleName)));
        if (missing) return {type: 'sourceFile', filePath: path.join(PKG, 'compat', missing[1])};
        throw e;
      }
      if (resolved.type === 'sourceFile' && compatFiles.length) {
        const swap = compatFiles.find(([re]) => re.test(resolved.filePath));
        if (swap) return {type: 'sourceFile', filePath: swap[1]};
      }
      return resolved;
    }
    return next(context, moduleName, platform);
  }

  // In a monorepo, dependencies are hoisted above the app: Metro must watch (and resolve from)
  // the directory that holds them.
  const modulesRoot = path.dirname(path.dirname(rnDir)); // .../node_modules/react-native -> ...
  const watch = new Set([...(config.watchFolders ?? []), PKG]);
  if (modulesRoot !== projectRoot) watch.add(modulesRoot);
  // Expo's Babel transformer gets the transform options Expo's CLI would add (routerRoot, engine)
  let transformer = config.transformer;
  const babelTransformer = transformer?.babelTransformerPath;
  if (expoMetro) {
    process.env.RNW_UPSTREAM_BABEL_TRANSFORMER = babelTransformer;
    process.env.RNW_EXPO_ROUTER_ROOT = expoRouterRoot(projectRoot);
    transformer = {...transformer, babelTransformerPath: path.join(PKG, 'metro-babel-transformer.js')};
  }
  // the inlined EXPO_PUBLIC_* values are part of every transform: a changed .env rebuilds
  const publicEnv = Object.entries(process.env).filter(([k]) => k.startsWith('EXPO_PUBLIC_')).sort();
  return {
    ...config,
    cacheVersion: publicEnv.length
      ? `${config.cacheVersion ?? ''}+env:${require('crypto').createHash('sha1').update(JSON.stringify([publicEnv, process.env.RNW_EXPO_ROUTER_ROOT])).digest('hex')}`
      : config.cacheVersion,
    transformer,
    watchFolders: [...watch],
    resolver: {
      ...config.resolver,
      platforms: [...platforms],
      resolveRequest,
      // this package may be linked from outside the app: resolve its imports (and the helpers
      // Babel injects into them) from the app's node_modules
      nodeModulesPaths: [...new Set([...(config.resolver?.nodeModulesPaths ?? []),
        path.join(projectRoot, 'node_modules'), path.join(modulesRoot, 'node_modules')])],
    },
  };
}

module.exports = {withWebOS, COMPAT, COMPAT_FILES, COMPAT_PACKAGES, MISSING_FILES};
