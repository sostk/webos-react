// react-native-device-info for webOS: the same API (v15), answered from the TV (react-native-webos's
// PlatformConstants: model, firmware, nduid, serial, memory, storage, app info) instead of the
// library's iOS / Android / Windows modules. Where a TV has no such thing (battery, carrier, GMS,
// location, notch) the value is the library's own default for an unsupported platform.
// Swapped in for 'react-native-device-info' by react-native-webos/metro when bundling for webOS.
import {Platform} from 'react-native';
import {Luna} from '../luna';

const C = Platform.constants ?? {};
const GB = 1024 * 1024 * 1024;
// "3 GB", "512 MB" -> bytes
function bytes(s) {
  const m = /([\d.]+)\s*([KMGT]?)B/i.exec(s ?? '');
  if (!m) return -1;
  return Math.round(parseFloat(m[1]) * {'': 1, K: 1024, M: 1024 ** 2, G: GB, T: 1024 * GB}[m[2].toUpperCase()]);
}
const totalMemory = bytes(C.ramSize);
const totalDisk = bytes(C.storageSize);
const startupTime = Date.now();

let ipAddress = 'unknown'; // the last one fetched
function fetchIpAddress() {
  return Luna.call('luna://com.webos.service.connectionmanager/getStatus', {})
    .then(r => (ipAddress = r?.wired?.ipAddress || r?.wifi?.ipAddress || 'unknown'))
    .catch(() => ipAddress);
}

export const getUniqueId = () => Promise.resolve(C.deviceId || 'unknown');
export const getUniqueIdSync = () => C.deviceId || 'unknown';
export const syncUniqueId = () => Promise.resolve(C.deviceId || 'unknown');
export const getInstanceId = () => Promise.resolve(C.deviceId || 'unknown');
export const getInstanceIdSync = () => C.deviceId || 'unknown';
export const getSerialNumber = () => Promise.resolve(C.serialNumber || 'unknown');
export const getSerialNumberSync = () => C.serialNumber || 'unknown';
export const getAndroidId = () => Promise.resolve('unknown');
export const getAndroidIdSync = () => 'unknown';
export const getAppSetId = () => Promise.resolve(({id: 'unknown', scope: -1}));
export const getIpAddress = () => fetchIpAddress();
export const getIpAddressSync = () => ipAddress;
export const isCameraPresent = () => Promise.resolve(false);
export const isCameraPresentSync = () => false;
export const getMacAddress = () => Promise.resolve(C.wiredMac || C.wifiMac || '02:00:00:00:00:00');
export const getMacAddressSync = () => C.wiredMac || C.wifiMac || '02:00:00:00:00:00';
export const getDeviceId = () => C.board || 'unknown';
export const getManufacturer = () => Promise.resolve('LG Electronics');
export const getManufacturerSync = () => 'LG Electronics';
export const getModel = () => C.model || 'unknown';
export const getBrand = () => 'LG';
export const getSystemName = () => 'webOS';
export const getSystemVersion = () => C.osVersion || 'unknown';
export const getBuildId = () => Promise.resolve(C.buildId || 'unknown');
export const getBuildIdSync = () => C.buildId || 'unknown';
export const getApiLevel = () => Promise.resolve(-1);
export const getApiLevelSync = () => -1;
export const getBundleId = () => C.appId || 'unknown';
export const getInstallerPackageName = () => Promise.resolve('unknown');
export const getInstallerPackageNameSync = () => 'unknown';
export const getApplicationName = () => C.appTitle || 'unknown';
export const getBuildNumber = () => C.appVersion || 'unknown';
export const getVersion = () => C.appVersion || 'unknown';
export const getReadableVersion = () => `${C.appVersion || 'unknown'}.${C.appVersion || 'unknown'}`;
export const getDeviceName = () => Promise.resolve(C.model ? `LG ${C.model}` : 'unknown');
export const getDeviceNameSync = () => C.model ? `LG ${C.model}` : 'unknown';
export const getUsedMemory = () => Promise.resolve(-1);
export const getUsedMemorySync = () => -1;
export const getUserAgent = () => Promise.resolve(`Mozilla/5.0 (Web0S; Linux/SmartTV) react-native-webos (webOS ${C.osVersion}; ${C.model})`);
export const getUserAgentSync = () => `Mozilla/5.0 (Web0S; Linux/SmartTV) react-native-webos (webOS ${C.osVersion}; ${C.model})`;
export const getFontScale = () => Promise.resolve(1);
export const getFontScaleSync = () => 1;
export const getBootloader = () => Promise.resolve('unknown');
export const getBootloaderSync = () => 'unknown';
export const getDevice = () => Promise.resolve(C.board || 'unknown');
export const getDeviceSync = () => C.board || 'unknown';
export const getDisplay = () => Promise.resolve(C.firmwareVersion || 'unknown');
export const getDisplaySync = () => C.firmwareVersion || 'unknown';
export const getFingerprint = () => Promise.resolve(C.buildId || 'unknown');
export const getFingerprintSync = () => C.buildId || 'unknown';
export const getHardware = () => Promise.resolve(C.hardwareId || 'unknown');
export const getHardwareSync = () => C.hardwareId || 'unknown';
export const getHost = () => Promise.resolve('unknown');
export const getHostSync = () => 'unknown';
export const getHostNames = () => Promise.resolve([]);
export const getHostNamesSync = () => [];
export const getProduct = () => Promise.resolve(C.model || 'unknown');
export const getProductSync = () => C.model || 'unknown';
export const getTags = () => Promise.resolve('unknown');
export const getTagsSync = () => 'unknown';
export const getType = () => Promise.resolve('unknown');
export const getTypeSync = () => 'unknown';
export const getBaseOs = () => Promise.resolve('webOS');
export const getBaseOsSync = () => 'webOS';
export const getPreviewSdkInt = () => Promise.resolve(-1);
export const getPreviewSdkIntSync = () => -1;
export const getSecurityPatch = () => Promise.resolve('unknown');
export const getSecurityPatchSync = () => 'unknown';
export const getCodename = () => Promise.resolve('unknown');
export const getCodenameSync = () => 'unknown';
export const getIncremental = () => Promise.resolve(C.firmwareVersion || 'unknown');
export const getIncrementalSync = () => C.firmwareVersion || 'unknown';
export const isEmulator = () => Promise.resolve(false);
export const isEmulatorSync = () => false;
export const isTablet = () => false;
export const isLowRamDevice = () => totalMemory > 0 && totalMemory < 1.5 * GB;
export const isDisplayZoomed = () => false;
export const isPinOrFingerprintSet = () => Promise.resolve(false);
export const isPinOrFingerprintSetSync = () => false;
export const hasNotch = () => false;
export const hasDynamicIsland = () => false;
export const hasGms = () => Promise.resolve(false);
export const hasGmsSync = () => false;
export const hasHms = () => Promise.resolve(false);
export const hasHmsSync = () => false;
export const getFirstInstallTime = () => Promise.resolve(-1);
export const getFirstInstallTimeSync = () => -1;
export const getInstallReferrer = () => Promise.resolve('unknown');
export const getInstallReferrerSync = () => 'unknown';
export const getLastUpdateTime = () => Promise.resolve(-1);
export const getLastUpdateTimeSync = () => -1;
export const getStartupTime = () => Promise.resolve(startupTime);
export const getStartupTimeSync = () => startupTime;
export const getCarrier = () => Promise.resolve('unknown');
export const getCarrierSync = () => 'unknown';
export const getTotalMemory = () => Promise.resolve(totalMemory);
export const getTotalMemorySync = () => totalMemory;
export const getMaxMemory = () => Promise.resolve(-1);
export const getMaxMemorySync = () => -1;
export const getTotalDiskCapacity = () => Promise.resolve(totalDisk);
export const getTotalDiskCapacitySync = () => totalDisk;
export const getTotalDiskCapacityOld = () => Promise.resolve(totalDisk);
export const getTotalDiskCapacityOldSync = () => totalDisk;
export const getFreeDiskStorage = () => Promise.resolve(-1);
export const getFreeDiskStorageSync = () => -1;
export const getFreeDiskStorageOld = () => Promise.resolve(-1);
export const getFreeDiskStorageOldSync = () => -1;
export const getBatteryLevel = () => Promise.resolve(-1);
export const getBatteryLevelSync = () => -1;
export const getPowerState = () => Promise.resolve(({}));
export const getPowerStateSync = () => ({});
export const isBatteryCharging = () => Promise.resolve(false);
export const isBatteryChargingSync = () => false;
export const isLandscape = () => Promise.resolve(true);
export const isLandscapeSync = () => true;
export const isAirplaneMode = () => Promise.resolve(false);
export const isAirplaneModeSync = () => false;
export const getDeviceType = () => 'Tv';
export const getDeviceTypeSync = () => 'Tv';
export const supportedAbis = () => Promise.resolve(['armeabi-v7a']);
export const supportedAbisSync = () => ['armeabi-v7a'];
export const supported32BitAbis = () => Promise.resolve(['armeabi-v7a']);
export const supported32BitAbisSync = () => ['armeabi-v7a'];
export const supported64BitAbis = () => Promise.resolve([]);
export const supported64BitAbisSync = () => [];
export const hasSystemFeature = _feature => Promise.resolve(false);
export const hasSystemFeatureSync = _feature => false;
export const isLowBatteryLevel = level => level >= 0 && level < 0.2;
export const getSystemAvailableFeatures = () => Promise.resolve([]);
export const getSystemAvailableFeaturesSync = () => [];
export const isLocationEnabled = () => Promise.resolve(false);
export const isLocationEnabledSync = () => false;
export const isHeadphonesConnected = () => Promise.resolve(false);
export const isHeadphonesConnectedSync = () => false;
export const isWiredHeadphonesConnected = () => Promise.resolve(false);
export const isWiredHeadphonesConnectedSync = () => false;
export const isBluetoothHeadphonesConnected = () => Promise.resolve(false);
export const isBluetoothHeadphonesConnectedSync = () => false;
export const isMouseConnected = () => Promise.resolve(false);
export const isMouseConnectedSync = () => false;
export const isKeyboardConnected = () => Promise.resolve(false);
export const isKeyboardConnectedSync = () => false;
export const getSupportedMediaTypeList = () => Promise.resolve([]);
export const getSupportedMediaTypeListSync = () => [];
export const isTabletMode = () => Promise.resolve(false);
export const getAvailableLocationProviders = () => Promise.resolve(({}));
export const getAvailableLocationProvidersSync = () => ({});
export const getBrightness = () => Promise.resolve(-1);
export const getBrightnessSync = () => -1;
export const getDeviceToken = () => Promise.resolve('unknown');
export const useBatteryLevel = () => null;
export const useBatteryLevelIsLow = () => null;
export const usePowerState = () => ({});
export const useIsHeadphonesConnected = () => ({loading: false, result: false});
export const useIsWiredHeadphonesConnected = () => ({loading: false, result: false});
export const useIsBluetoothHeadphonesConnected = () => ({loading: false, result: false});
export const useFirstInstallTime = () => ({loading: false, result: -1});
export const useDeviceName = () => ({loading: false, result: C.model ? `LG ${C.model}` : 'unknown'});
export const useHasSystemFeature = () => ({loading: false, result: false});
export const useIsEmulator = () => ({loading: false, result: false});
export const useManufacturer = () => ({loading: false, result: 'LG Electronics'});
export const useBrightness = () => null;

const DeviceInfo = {
  getUniqueId,
  getUniqueIdSync,
  syncUniqueId,
  getInstanceId,
  getInstanceIdSync,
  getSerialNumber,
  getSerialNumberSync,
  getAndroidId,
  getAndroidIdSync,
  getAppSetId,
  getIpAddress,
  getIpAddressSync,
  isCameraPresent,
  isCameraPresentSync,
  getMacAddress,
  getMacAddressSync,
  getDeviceId,
  getManufacturer,
  getManufacturerSync,
  getModel,
  getBrand,
  getSystemName,
  getSystemVersion,
  getBuildId,
  getBuildIdSync,
  getApiLevel,
  getApiLevelSync,
  getBundleId,
  getInstallerPackageName,
  getInstallerPackageNameSync,
  getApplicationName,
  getBuildNumber,
  getVersion,
  getReadableVersion,
  getDeviceName,
  getDeviceNameSync,
  getUsedMemory,
  getUsedMemorySync,
  getUserAgent,
  getUserAgentSync,
  getFontScale,
  getFontScaleSync,
  getBootloader,
  getBootloaderSync,
  getDevice,
  getDeviceSync,
  getDisplay,
  getDisplaySync,
  getFingerprint,
  getFingerprintSync,
  getHardware,
  getHardwareSync,
  getHost,
  getHostSync,
  getHostNames,
  getHostNamesSync,
  getProduct,
  getProductSync,
  getTags,
  getTagsSync,
  getType,
  getTypeSync,
  getBaseOs,
  getBaseOsSync,
  getPreviewSdkInt,
  getPreviewSdkIntSync,
  getSecurityPatch,
  getSecurityPatchSync,
  getCodename,
  getCodenameSync,
  getIncremental,
  getIncrementalSync,
  isEmulator,
  isEmulatorSync,
  isTablet,
  isLowRamDevice,
  isDisplayZoomed,
  isPinOrFingerprintSet,
  isPinOrFingerprintSetSync,
  hasNotch,
  hasDynamicIsland,
  hasGms,
  hasGmsSync,
  hasHms,
  hasHmsSync,
  getFirstInstallTime,
  getFirstInstallTimeSync,
  getInstallReferrer,
  getInstallReferrerSync,
  getLastUpdateTime,
  getLastUpdateTimeSync,
  getStartupTime,
  getStartupTimeSync,
  getCarrier,
  getCarrierSync,
  getTotalMemory,
  getTotalMemorySync,
  getMaxMemory,
  getMaxMemorySync,
  getTotalDiskCapacity,
  getTotalDiskCapacitySync,
  getTotalDiskCapacityOld,
  getTotalDiskCapacityOldSync,
  getFreeDiskStorage,
  getFreeDiskStorageSync,
  getFreeDiskStorageOld,
  getFreeDiskStorageOldSync,
  getBatteryLevel,
  getBatteryLevelSync,
  getPowerState,
  getPowerStateSync,
  isBatteryCharging,
  isBatteryChargingSync,
  isLandscape,
  isLandscapeSync,
  isAirplaneMode,
  isAirplaneModeSync,
  getDeviceType,
  getDeviceTypeSync,
  supportedAbis,
  supportedAbisSync,
  supported32BitAbis,
  supported32BitAbisSync,
  supported64BitAbis,
  supported64BitAbisSync,
  hasSystemFeature,
  hasSystemFeatureSync,
  isLowBatteryLevel,
  getSystemAvailableFeatures,
  getSystemAvailableFeaturesSync,
  isLocationEnabled,
  isLocationEnabledSync,
  isHeadphonesConnected,
  isHeadphonesConnectedSync,
  isWiredHeadphonesConnected,
  isWiredHeadphonesConnectedSync,
  isBluetoothHeadphonesConnected,
  isBluetoothHeadphonesConnectedSync,
  isMouseConnected,
  isMouseConnectedSync,
  isKeyboardConnected,
  isKeyboardConnectedSync,
  getSupportedMediaTypeList,
  getSupportedMediaTypeListSync,
  isTabletMode,
  getAvailableLocationProviders,
  getAvailableLocationProvidersSync,
  getBrightness,
  getBrightnessSync,
  getDeviceToken,
  useBatteryLevel,
  useBatteryLevelIsLow,
  usePowerState,
  useIsHeadphonesConnected,
  useIsWiredHeadphonesConnected,
  useIsBluetoothHeadphonesConnected,
  useFirstInstallTime,
  useDeviceName,
  useHasSystemFeature,
  useIsEmulator,
  useManufacturer,
  useBrightness,
};

export {DeviceInfo};
export default DeviceInfo;
