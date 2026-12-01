/**
 * Metro support for the `webos` platform.
 *
 *   // metro.config.js
 *   const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
 *   const {withWebOS} = require('react-native-webos/metro');
 *   module.exports = withWebOS(mergeConfig(getDefaultConfig(__dirname), {}));
 *
 * React Native splits a few modules per platform (Foo.android.js / Foo.ios.js, with a type-only
 * Foo.js shim). For `--platform webos` this resolver serves react-native-webos/overrides/<same path>
 * instead. Override files are written as if they sat at that path inside react-native: their
 * relative imports resolve against the react-native package, so no fork or copy of RN is needed.
 */
const fs = require('fs');
const path = require('path');

const OVERRIDES = path.join(__dirname, 'overrides');

function overrideFor(rnDir, absTarget) {
  const rel = path.relative(rnDir, absTarget);
  if (rel.startsWith('..') || path.isAbsolute(rel)) return null;
  const candidate = path.join(OVERRIDES, rel.replace(/\.js$/, '') + '.js');
  return fs.existsSync(candidate) ? candidate : null;
}

function withWebOS(config) {
  const projectRoot = config.projectRoot || process.cwd();
  const rnDir = path.dirname(require.resolve('react-native/package.json', {paths: [projectRoot]}));
  const upstream = config.resolver && config.resolver.resolveRequest;
  const platforms = new Set([...(config.resolver?.platforms ?? ['ios', 'android']), 'webos']);

  function resolveRequest(context, moduleName, platform) {
    const next = upstream ?? context.resolveRequest;
    if (platform === 'webos') {
      let origin = context.originModulePath;
      // an override's own relative imports resolve as if it lived inside react-native
      if (origin.startsWith(OVERRIDES + path.sep)) {
        origin = path.join(rnDir, path.relative(OVERRIDES, origin));
        context = {...context, originModulePath: origin};
      }
      let target = null;
      if (moduleName.startsWith('.') && origin.startsWith(rnDir + path.sep)) {
        target = path.resolve(path.dirname(origin), moduleName);
      } else if (moduleName.startsWith('react-native/')) {
        target = path.join(rnDir, moduleName.slice('react-native/'.length));
      }
      const override = target && overrideFor(rnDir, target);
      if (override) return {type: 'sourceFile', filePath: override};
    }
    return next(context, moduleName, platform);
  }

  return {
    ...config,
    watchFolders: [...(config.watchFolders ?? []), fs.realpathSync(__dirname)],
    resolver: {
      ...config.resolver,
      platforms: [...platforms],
      resolveRequest,
      // this package may be linked from outside the app: resolve its imports (and the helpers
      // Babel injects into them) from the app's node_modules
      nodeModulesPaths: [...(config.resolver?.nodeModulesPaths ?? []), path.join(projectRoot, 'node_modules')],
    },
  };
}

module.exports = {withWebOS};
