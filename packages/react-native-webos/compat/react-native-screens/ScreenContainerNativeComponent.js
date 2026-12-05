// react-native-screens' native ScreenContainer (and ScreenNavigationContainer) for webOS: a view.
// Its screens hide themselves while inactive (activityState 0, ScreenNativeComponent.js), as the
// native container detaches them. Used by @react-navigation/stack and bottom-tabs.
// Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef} from 'react';
import {View} from 'react-native';

const ScreenContainer = forwardRef(function ScreenContainer({hasTwoStates, ...props}, ref) {
  return <View ref={ref} collapsable={false} {...props} />;
});

export default ScreenContainer;
