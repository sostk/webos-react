// react-native-screens' native Screen for webOS: a view that sends the lifecycle events the
// native one would (react-navigation turns onAppear / onDisappear into transitionEnd and
// transitionStart). Which screens show is ScreenStackNativeComponent.js's job.
// Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef, useEffect, useRef} from 'react';
import {View} from 'react-native';

const event = {nativeEvent: {}};

const Screen = forwardRef(function Screen(props, ref) {
  const {style, children, pointerEvents, testID, nativeID} = props;
  const latest = useRef(props);
  latest.current = props;
  useEffect(() => {
    const p = latest.current;
    p.onWillAppear?.(event);
    p.onAppear?.(event);
    return () => {
      latest.current.onWillDisappear?.(event);
      latest.current.onDisappear?.(event);
    };
  }, []);
  return (
    <View ref={ref} style={style} pointerEvents={pointerEvents} testID={testID} nativeID={nativeID} collapsable={false}>
      {children}
    </View>
  );
});

export default Screen;
