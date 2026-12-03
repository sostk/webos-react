// react-native-gesture-handler/ReanimatedDrawerLayout for webOS: the drawer is opened and closed by
// the ref's openDrawer() / closeDrawer() (a TV can't swipe from the edge), sliding over the
// content (or beside it, for drawerType BACK / SLIDE). BACK closes an open drawer.
import React, {forwardRef, useEffect, useImperativeHandle, useMemo, useRef, useState} from 'react';
import {Animated, BackHandler, Pressable, View} from 'react-native';

export const DrawerPosition = {LEFT: 0, RIGHT: 1, 0: 'LEFT', 1: 'RIGHT'};
export const DrawerState = {IDLE: 0, DRAGGING: 1, SETTLING: 2, 0: 'IDLE', 1: 'DRAGGING', 2: 'SETTLING'};
export const DrawerType = {FRONT: 0, BACK: 1, SLIDE: 2, 0: 'FRONT', 1: 'BACK', 2: 'SLIDE'};
export const DrawerLockMode = {UNLOCKED: 0, LOCKED_CLOSED: 1, LOCKED_OPEN: 2, 0: 'UNLOCKED', 1: 'LOCKED_CLOSED', 2: 'LOCKED_OPEN'};
export const DrawerKeyboardDismissMode = {NONE: 0, ON_DRAG: 1, 0: 'NONE', 1: 'ON_DRAG'};

const FILL = {position: 'absolute', left: 0, right: 0, top: 0, bottom: 0};

const DrawerLayout = forwardRef(function DrawerLayout(
  {children, renderNavigationView, drawerPosition = DrawerPosition.LEFT, drawerWidth = 200, drawerType = DrawerType.FRONT,
    drawerBackgroundColor, drawerLockMode = DrawerLockMode.UNLOCKED, overlayColor = 'rgba(0, 0, 0, 0.7)',
    animationSpeed, onDrawerOpen, onDrawerClose, onDrawerStateChanged, drawerContainerStyle, contentContainerStyle,
    ...rest}, ref) {
  const [open, setOpen] = useState(drawerLockMode === DrawerLockMode.LOCKED_OPEN);
  const progress = useRef(new Animated.Value(open ? 1 : 0)).current;
  const right = drawerPosition === DrawerPosition.RIGHT || drawerPosition === 'right';
  const move = useMemo(() => (to, options) => {
    if (drawerLockMode === DrawerLockMode.LOCKED_CLOSED && to) return;
    if (drawerLockMode === DrawerLockMode.LOCKED_OPEN && !to) return;
    onDrawerStateChanged?.(DrawerState.SETTLING, to);
    setOpen(to);
    Animated.timing(progress, {toValue: to ? 1 : 0, duration: options?.animated === false ? 0 : 220, useNativeDriver: true})
      .start(() => {
        onDrawerStateChanged?.(DrawerState.IDLE, to);
        (to ? onDrawerOpen : onDrawerClose)?.();
      });
  }, [drawerLockMode, onDrawerOpen, onDrawerClose, onDrawerStateChanged, progress]);
  useImperativeHandle(ref, () => ({openDrawer: o => move(true, o), closeDrawer: o => move(false, o)}), [move]);
  useEffect(() => {
    if (!open) return undefined;
    const sub = BackHandler.addEventListener('hardwareBackPress', () => { move(false); return true; });
    return () => sub.remove();
  }, [open, move]);

  const offset = progress.interpolate({inputRange: [0, 1], outputRange: [right ? drawerWidth : -drawerWidth, 0]});
  const contentShift = drawerType === DrawerType.FRONT ? 0
    : progress.interpolate({inputRange: [0, 1], outputRange: [0, right ? -drawerWidth : drawerWidth]});
  return (
    <View style={[{flex: 1, overflow: 'hidden'}, contentContainerStyle]} {...rest}>
      <Animated.View style={{flex: 1, transform: [{translateX: contentShift}]}}>{children}</Animated.View>
      {open ? (
        <Animated.View style={[FILL, {backgroundColor: overlayColor, opacity: progress}]}>
          <Pressable style={{flex: 1}} focusable={false} onPress={() => move(false)} />
        </Animated.View>
      ) : null}
      <Animated.View pointerEvents={open ? 'auto' : 'none'}
                     style={[{position: 'absolute', top: 0, bottom: 0, width: drawerWidth, backgroundColor: drawerBackgroundColor},
                       right ? {right: 0} : {left: 0}, drawerContainerStyle, {transform: [{translateX: offset}]}]}>
        {open || drawerLockMode === DrawerLockMode.LOCKED_OPEN ? renderNavigationView(progress) : null}
      </Animated.View>
    </View>
  );
});

export default DrawerLayout;
