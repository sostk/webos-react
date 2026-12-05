// The Android view config: TV focus props (focusable, hasTVPreferredFocus, nextFocusUp/Down/
// Left/Right) and focus/blur/click events are in it. Plus TVFocusGuideView's props, and iOS's
// accessibilityElementsHidden (Audio Guidance leaves those views out; aria-hidden sets it too).
import PlatformBaseViewConfigAndroid from './BaseViewConfig.android';

const PlatformBaseViewConfigWebOS = {
  ...PlatformBaseViewConfigAndroid,
  validAttributes: {
    ...PlatformBaseViewConfigAndroid.validAttributes,
    accessibilityElementsHidden: true,
    tvFocusGuide: true,
    tvFocusDisabled: true,
    tvFocusDestinations: true,
    tvAutoFocus: true,
    trapFocusUp: true,
    trapFocusDown: true,
    trapFocusLeft: true,
    trapFocusRight: true,
  },
};

export default PlatformBaseViewConfigWebOS;
