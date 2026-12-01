/**
 * Metro support for the `webos` platform.
 *
 *   // metro.config.js
 *   const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
 *   const {withWebOS} = require('react-native-webos/metro');
 *   module.exports = withWebOS(mergeConfig(getDefaultConfig(__dirname), {}));
 *
 * React Native splits a few modules per platform (Foo.android.js / Foo.ios.js, with a type-only
 * Foo.js shim). This package mirrors react-native's layout with webOS variants:
 * react-native-webos/Libraries/.../Foo.webos.js stands for react-native/Libraries/.../Foo.js when
 * bundling for `--platform webos`. A variant is written as if it sat next to the module it
 * replaces: its relative imports resolve inside react-native, so RN is neither forked nor copied.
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
const isVariant = file => file.endsWith('.webos.js') && MIRRORED.some(d => file.startsWith(d));

function withWebOS(config) {
  const projectRoot = config.projectRoot || process.cwd();
  const rnDir = path.dirname(require.resolve('react-native/package.json', {paths: [projectRoot]}));
  const upstream = config.resolver && config.resolver.resolveRequest;
  const platforms = new Set([...(config.resolver?.platforms ?? ['ios', 'android']), 'webos']);

  function resolveRequest(context, moduleName, platform) {
    const next = upstream ?? context.resolveRequest;
    if (platform === 'webos') {
      let origin = context.originModulePath;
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
      if (variant) return {type: 'sourceFile', filePath: variant};
    }
    return next(context, moduleName, platform);
  }

  // In a monorepo, dependencies are hoisted above the app: Metro must watch (and resolve from)
  // the directory that holds them.
  const modulesRoot = path.dirname(path.dirname(rnDir)); // .../node_modules/react-native -> ...
  const watch = new Set([...(config.watchFolders ?? []), PKG]);
  if (modulesRoot !== projectRoot) watch.add(modulesRoot);
  return {
    ...config,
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

module.exports = {withWebOS};
