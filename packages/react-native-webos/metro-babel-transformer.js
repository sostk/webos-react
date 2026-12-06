// The app's Babel transformer (Expo's, from expo/metro-config), given the transform options Expo's
// CLI adds to every bundle request: what `react-native bundle` and a webOS dev build lack.
//   routerRoot  expo-router's routes directory (RNW_EXPO_ROUTER_ROOT, set by withWebOS)
//   engine      hermes
// Used by react-native-webos/metro's withWebOS when the app's transformer is Expo's.
const upstream = require(process.env.RNW_UPSTREAM_BABEL_TRANSFORMER);

module.exports = {
  ...upstream,
  transform(args) {
    const options = args.options ?? {};
    const custom = {engine: 'hermes', ...options.customTransformOptions};
    if (custom.routerRoot == null && process.env.RNW_EXPO_ROUTER_ROOT) custom.routerRoot = process.env.RNW_EXPO_ROUTER_ROOT;
    return upstream.transform({...args, options: {...options, customTransformOptions: custom}});
  },
};
