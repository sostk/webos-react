// react-native-screens' header subviews (headerLeft / headerRight / headerTitle views, the search
// bar, a custom back image) for webOS, laid out in the header bar (ScreenStackHeaderConfigNativeComponent.js)
// by type: left, right and the search bar in the row (react-navigation stretches the left one,
// which then carries the title), center over the middle between them, back inside the header's
// back button. Each reports where it is, for the header to keep a centred title clear of them.
// A centred title is given the header's own title size (TV, not phone).
// Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef, useContext, useLayoutEffect} from 'react';
import {StyleSheet, View} from 'react-native';
import {HeaderSlotsContext} from './context';

const Subview = forwardRef(function Subview({type = 'left', style, children}, ref) {
  const slots = useContext(HeaderSlotsContext);
  useLayoutEffect(() => slots?.register(type), [slots, type]);
  useLayoutEffect(() => {
    if (type !== 'back') return undefined;
    slots?.setBackIcon(children);
    return () => slots?.setBackIcon(null);
  }, [slots, type, children]);
  if (type === 'back') return null;
  if (type === 'center' || type === 'title') {
    return (
      <View ref={ref} pointerEvents="box-none" style={[StyleSheet.absoluteFill, slots?.centerInsets, styles.center]}>
        <View pointerEvents="box-none" style={[styles.centerInner, style]}>{React.Children.map(children, tvTitle)}</View>
      </View>
    );
  }
  return (
    <View ref={ref} pointerEvents="box-none" onLayout={e => slots?.report(type, e.nativeEvent.layout)}
      style={[styles.row, type !== 'left' && styles.end, style]}>
      {children}
    </View>
  );
});

// A centred title (headerTitleAlign 'center') is react-navigation's HeaderTitle (a Text taking
// tintColor) at its phone size: given the header's own title size unless headerTitleStyle sets one.
function tvTitle(child) {
  if (!React.isValidElement(child) || !('tintColor' in child.props) || typeof child.props.children !== 'string') return child;
  const flat = StyleSheet.flatten(child.props.style) ?? {};
  return React.cloneElement(child, {style: [TITLE, flat]});
}
const TITLE = {fontSize: 34, fontWeight: '500'}; // (as the header's own title)

const styles = StyleSheet.create({
  row: {flexDirection: 'row', alignItems: 'center', minWidth: 0},
  end: {marginLeft: 'auto', flexShrink: 0}, // (the title is what gets cut short)
  center: {alignItems: 'center', justifyContent: 'center'},
  centerInner: {maxWidth: '100%', flexDirection: 'row', alignItems: 'center'},
});

export default Subview;
