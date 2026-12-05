// react-native-screens' native ScreenStack for webOS. On iOS/Android the native stack shows only
// its top screen and detaches the others; drawn as a plain view they all stayed on screen, under
// the top one, and kept taking the remote's focus (an arrow from a pushed screen could land on
// the hidden one under it). Here the screens under the top stay mounted (their state, scroll
// positions and images kept) at opacity 0, which the runtime neither paints nor focuses.
// No transition animation. Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef, useEffect} from 'react';
import {StyleSheet, View} from 'react-native';

const ScreenStack = forwardRef(function ScreenStack({children, style, onFinishTransitioning, pointerEvents, testID, nativeID}, ref) {
  const screens = React.Children.toArray(children).filter(Boolean);
  const top = screens.length - 1;
  const topKey = screens[top]?.key;
  useEffect(() => { onFinishTransitioning?.({nativeEvent: {}}); }, [topKey]); // eslint-disable-line react-hooks/exhaustive-deps
  return (
    <View ref={ref} style={style} pointerEvents={pointerEvents} testID={testID} nativeID={nativeID}>
      {screens.map((screen, i) => (
        <View key={screen.key} collapsable={false} style={[StyleSheet.absoluteFill, i !== top && styles.hidden]}>
          {screen}
        </View>
      ))}
    </View>
  );
});

const styles = StyleSheet.create({hidden: {opacity: 0}});

export default ScreenStack;
