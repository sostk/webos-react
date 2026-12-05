const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
const {withWebOS} = require('react-native-webos/metro');

module.exports = withWebOS(mergeConfig(getDefaultConfig(__dirname), {}));
