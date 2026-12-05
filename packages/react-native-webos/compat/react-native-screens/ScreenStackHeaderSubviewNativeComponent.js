// react-native-screens' header subviews (headerLeft / headerRight / headerTitle views) for webOS:
// laid out in the header bar (ScreenStackHeaderConfigNativeComponent.js) by type: left and right
// in the row (react-navigation stretches the left one, which then carries the title), center over
// the middle. A custom back image (type back) is not drawn: the header's own arrow is.
// Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef, useContext, useLayoutEffect} from 'react';
import {StyleSheet, View} from 'react-native';
import {HeaderSlotsContext} from './context';

const Subview = forwardRef(function Subview({type = 'left', style, children}, ref) {
  const slots = useContext(HeaderSlotsContext);
  useLayoutEffect(() => slots?.register(type), [slots, type]);
  if (type === 'back' || type === 'searchBar') return null;
  const place = type === 'center' || type === 'title' ? styles.center : type === 'right' ? styles.right : styles.left;
  return (
    <View ref={ref} pointerEvents="box-none" style={[place, style]}>
      {type === 'center' || type === 'title' ? <View pointerEvents="box-none">{children}</View> : children}
    </View>
  );
});

const styles = StyleSheet.create({
  left: {flexDirection: 'row', alignItems: 'center'},
  right: {flexDirection: 'row', alignItems: 'center', marginLeft: 'auto'},
  center: {...StyleSheet.absoluteFillObject, alignItems: 'center', justifyContent: 'center'},
});

export default Subview;
