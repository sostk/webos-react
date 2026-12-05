// react-native-screens' native header (ScreenStackHeaderConfig) for webOS, drawn as views: the
// bar Android's native stack draws, with react-navigation's options as it passes them (title,
// colours, headerShown, headerTransparent, headerShadowVisible, headerLeft/Right/Title views,
// headerSearchBarOptions, headerBackIcon). An opaque header moves its screen down
// (ScreenStackNativeComponent.js) and sits above it; a transparent one floats over the screen.
// From the second screen on there is a back arrow (or headerBackIcon; unless hidden), for the
// Magic Remote's pointer: the remote's BACK key goes back as before and the arrow takes no focus.
// A title is cut short (ellipsis) before the views beside it; a centred one (headerTitleAlign
// 'center') is centred on the bar, clear of the wider side.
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
  // where the row's parts are (bar coordinates), so a centred title stays clear of them: it is
  // centred on the bar, between insets as wide as the wider side
  const [barWidth, setBarWidth] = useState(0);
  const [extents, setExtents] = useState({}); // back/left: their right edge; right/searchBar: left edge
  const report = useCallback((type, {x, width}) => {
    const v = type === 'left' || type === 'back' ? x + width : x;
    setExtents(e => (e[type] === v ? e : {...e, [type]: v}));
  }, []);
  const [backIcon, setBackIcon] = useState(null);
  const leftEdge = Math.max(extents.back ?? 0, extents.left ?? 0, 48);
  const rightStarts = [extents.right, extents.searchBar].filter(v => v != null);
  const rightEdge = barWidth > 0 && rightStarts.length ? barWidth - Math.min(...rightStarts) : 48;
  const side = Math.max(leftEdge, rightEdge) + 16;
  const centerInsets = useMemo(() => ({left: side, right: side}), [side]);
  const slotsValue = useMemo(() => ({register, report, setBackIcon, centerInsets}), [register, report, centerInsets]);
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
    <View ref={ref} pointerEvents="box-none" onLayout={e => setBarWidth(e.nativeEvent.layout.width)} style={[styles.bar, {backgroundColor: bg, direction},
      host && !translucent && {top: -HEADER_HEIGHT},
      !translucent && !hideShadow && styles.shadow]}>
      {showBack && (
        <Pressable focusable={false} onPress={host?.onBack} hitSlop={16} style={styles.back} accessibilityRole="button"
          accessibilityLabel="Back" onLayout={e => report('back', e.nativeEvent.layout)}>
          {React.isValidElement(backIcon) // react-native-screens' <Image>, unsized (Android sizes it from the bitmap)
            ? React.cloneElement(backIcon, {resizeMode: 'contain', style: [styles.backIcon, backIcon.props.style]})
            : <View style={[styles.chevron, {borderColor: tint}]} />}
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
  back: {minWidth: 40, height: 40, alignItems: 'center', justifyContent: 'center'},
  backIcon: {width: 40, height: 40},
  chevron: {width: 22, height: 22, borderLeftWidth: 4, borderBottomWidth: 4, transform: [{translateX: 4}, {rotate: '45deg'}]},
  title: {flex: 1, minWidth: 0, fontSize: 34, fontWeight: '500'},
});

export default Header;
