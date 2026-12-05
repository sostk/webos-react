// react-native-screens' native header (ScreenStackHeaderConfig) for webOS, drawn as views: the
// bar Android's native stack draws, with react-navigation's options as it passes them (title,
// colours, headerShown, headerTransparent, headerShadowVisible, headerLeft/Right/Title views). An
// opaque header moves its screen down (ScreenStackNativeComponent.js) and sits above it; a
// transparent one floats over the screen. From the second screen on there is a back arrow (unless hidden), for the Magic
// Remote's pointer: the remote's BACK key goes back as before and the arrow takes no focus.
// Swapped in by react-native-webos/metro (file-level compat).
import React, {forwardRef, useCallback, useContext, useLayoutEffect, useMemo, useState} from 'react';
import {Pressable, StyleSheet, Text, View} from 'react-native';
import {HeaderHostContext, HeaderSlotsContext} from './context';

export const HEADER_HEIGHT = 88;

const Header = forwardRef(function Header(props, ref) {
  const {hidden, translucent, title, titleColor, titleFontFamily, titleFontSize, titleFontWeight, backgroundColor,
    color, hideBackButton, hideShadow, backButtonInCustomView, direction, children} = props;
  const host = useContext(HeaderHostContext);
  const [slots, setSlots] = useState({});
  const register = useCallback(type => {
    setSlots(s => ({...s, [type]: (s[type] ?? 0) + 1}));
    return () => setSlots(s => ({...s, [type]: s[type] - 1}));
  }, []);
  const slotsValue = useMemo(() => ({register}), [register]);
  useLayoutEffect(() => {
    host?.setInset(hidden || translucent ? 0 : HEADER_HEIGHT);
  }, [host, hidden, translucent]);
  useLayoutEffect(() => () => host?.setInset(0), [host]);
  if (hidden) return null;
  const tint = color ?? titleColor ?? '#000';
  // the title is the native header's own unless a left or center view brings it
  const ownTitle = !slots.left && !slots.center && !slots.title;
  const showBack = (host?.index ?? 0) > 0 && !hideBackButton && (!slots.left || backButtonInCustomView);
  const bg = translucent ? (backgroundColor ?? 'transparent') : (backgroundColor ?? '#fff');
  return (
    <View ref={ref} pointerEvents="box-none" style={[styles.bar, {backgroundColor: bg, direction},
      host && !translucent && {top: -HEADER_HEIGHT},
      !translucent && !hideShadow && styles.shadow]}>
      {showBack && (
        <Pressable focusable={false} onPress={host?.onBack} hitSlop={16} style={styles.back} accessibilityRole="button"
          accessibilityLabel="Back">
          <View style={[styles.chevron, {borderColor: tint}]} />
        </Pressable>
      )}
      {ownTitle && (
        <Text numberOfLines={1} style={[styles.title, {color: titleColor ?? tint},
          titleFontFamily && {fontFamily: titleFontFamily}, titleFontSize && {fontSize: titleFontSize},
          titleFontWeight && {fontWeight: titleFontWeight}]}>
          {title}
        </Text>
      )}
      <HeaderSlotsContext.Provider value={slotsValue}>{children}</HeaderSlotsContext.Provider>
    </View>
  );
});

const styles = StyleSheet.create({
  bar: {position: 'absolute', top: 0, left: 0, right: 0, height: HEADER_HEIGHT, flexDirection: 'row',
    alignItems: 'center', paddingHorizontal: 48, gap: 24},
  shadow: {boxShadow: '0px 2px 6px rgba(0,0,0,0.25)'},
  back: {width: 40, height: 40, alignItems: 'center', justifyContent: 'center'},
  chevron: {width: 22, height: 22, borderLeftWidth: 4, borderBottomWidth: 4, transform: [{translateX: 4}, {rotate: '45deg'}]},
  title: {flex: 1, fontSize: 34, fontWeight: '500'},
});

export default Header;
