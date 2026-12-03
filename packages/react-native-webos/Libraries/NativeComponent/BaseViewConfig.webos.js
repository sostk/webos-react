// The Android view config: TV focus props (focusable, hasTVPreferredFocus, nextFocusUp/Down/
// Left/Right) and focus/blur/click events are in it. Plus TVFocusGuideView's props.
import PlatformBaseViewConfigAndroid from './BaseViewConfig.android';

const PlatformBaseViewConfigWebOS = {
  ...PlatformBaseViewConfigAndroid,
  validAttributes: {
    ...PlatformBaseViewConfigAndroid.validAttributes,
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
