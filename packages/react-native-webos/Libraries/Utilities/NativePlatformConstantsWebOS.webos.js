// webOS platform constants, from the native PlatformConstants module of react-native-webos.
// getConstants(): {reactNativeVersion: {major, minor, patch, prerelease}, isTesting,
//   isDisableAnimations, osVersion ("6.5.3"), osName ("webOS TV"), model, board, firmwareVersion}
import * as TurboModuleRegistry from '../TurboModule/TurboModuleRegistry';

export default TurboModuleRegistry.getEnforcing('PlatformConstants');
