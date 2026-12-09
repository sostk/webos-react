const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
const {withWebOS} = require('react-native-webos-core/metro');

const defaults = getDefaultConfig(__dirname);
// .lottie files (lottie-react-native) are assets, as its README asks on every platform
module.exports = withWebOS(mergeConfig(defaults, {resolver: {assetExts: [...defaults.resolver.assetExts, 'lottie']}}));
