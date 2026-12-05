// react-native-screens' native Screen for webOS: a view. An inactive one (activityState 0: a
// tab not shown, a preloaded stack screen) is hidden at opacity 0, which the runtime neither
// paints nor focuses, as the native container detaches it. In a native stack its props go to the
// stack (ScreenStackNativeComponent.js), which animates it by stackAnimation, sends its lifecycle
// events and takes its header's back arrow to onHeaderBackButtonClicked. Outside one (tabs), it
// sends onWillAppear/onAppear when it becomes active and onWillDisappear/onDisappear when not.
// Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef, useContext, useEffect, useRef} from 'react';
import {View} from 'react-native';
import {HeaderHostContext} from './context';

const event = {nativeEvent: {}};

const Screen = forwardRef(function Screen(props, ref) {
  const {style, children, pointerEvents, testID, nativeID, activityState} = props;
  const host = useContext(HeaderHostContext);
  host?.register(props); // the stack reads them when it animates or sends events
  const inactive = activityState === 0;
  const latest = useRef(props);
  latest.current = props;
  const inStack = host != null;
  useEffect(() => {
    if (inStack) return;
    const p = latest.current;
    if (inactive) { p.onWillDisappear?.(event); p.onDisappear?.(event); }
    else { p.onWillAppear?.(event); p.onAppear?.(event); }
  }, [inactive, inStack]);
  return (
    <View ref={ref} style={[style, inactive && hidden]} pointerEvents={inactive ? 'none' : pointerEvents}
      testID={testID} nativeID={nativeID} collapsable={false}>
      {children}
    </View>
  );
});

const hidden = {opacity: 0};

export default Screen;
