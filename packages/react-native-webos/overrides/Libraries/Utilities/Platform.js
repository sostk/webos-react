// Platform for LG webOS: Platform.OS === 'webos'.
import NativePlatformConstantsWebOS from './NativePlatformConstantsWebOS';

const Platform = {
  __constants: null,
  OS: 'webos',
  get Version() {
    return this.constants.osVersion;
  },
  get constants() {
    if (this.__constants == null) {
      this.__constants = NativePlatformConstantsWebOS.getConstants();
    }
    return this.__constants;
  },
  get isTesting() {
    return __DEV__ ? this.constants.isTesting === true : false;
  },
  get isDisableAnimations() {
    return this.constants.isDisableAnimations ?? this.isTesting;
  },
  get isPad() {
    return false;
  },
  get isTV() {
    return true;
  },
  get isVision() {
    return false;
  },
  select: spec => ('webos' in spec ? spec.webos : 'native' in spec ? spec.native : spec.default),
};

export default Platform;
