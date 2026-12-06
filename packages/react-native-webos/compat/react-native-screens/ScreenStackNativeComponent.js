// react-native-screens' native ScreenStack for webOS. On iOS/Android the native stack shows only
// its top screen and detaches the others; drawn as a plain view they all stayed on screen, under
// the top one, and kept taking the remote's focus. Here the screens under the top stay mounted
// (their state, scroll positions and images kept) at opacity 0, which the runtime neither paints
// nor focuses. A push animates the new top screen in by its `stackAnimation` (default: slide from
// the right), a pop animates the leaving screen out: react-navigation has already removed it, so
// its last element is kept rendered until then.
// Like the native stack it also hosts each screen's header (ScreenStackHeaderConfigNativeComponent.js;
// an opaque one moves the screen down), takes its back arrow to the screen's
// onHeaderBackButtonClicked, and sends the screens' appear / disappear events, which
// react-navigation turns into transitionStart/End. Reanimated's shared element transitions learn
// from it which screen is leaving (StackScreenContext), and a pop waits for their flights. Each Screen (ScreenNativeComponent.js) hands
// its props to the stack through the header host context.
// Swapped in by react-native-webos/metro.
import React, {forwardRef, useEffect, useRef, useState} from 'react';
import {Animated, Easing, StyleSheet, View} from 'react-native';
import {HeaderHostContext, sharedFlights, StackScreenContext} from './context';

const DURATION = 250;

// the transform/opacity of the moving screen at progress p (0: off, 1: in place)
function motion(kind, p, w, h) {
  switch (kind) {
    case 'none':
      return null;
    case 'pending':
      return {opacity: 0};
    case 'fade':
      return {opacity: p};
    case 'slide_from_bottom':
      return {transform: [{translateY: p.interpolate({inputRange: [0, 1], outputRange: [h, 0]})}]};
    case 'fade_from_bottom':
      return {opacity: p, transform: [{translateY: p.interpolate({inputRange: [0, 1], outputRange: [h * 0.08, 0]})}]};
    case 'slide_from_left':
      return {transform: [{translateX: p.interpolate({inputRange: [0, 1], outputRange: [-w, 0]})}]};
    default: // default, simple_push, slide_from_right, ios_from_right, ...
      return {transform: [{translateX: p.interpolate({inputRange: [0, 1], outputRange: [w, 0]})}]};
  }
}

const ScreenStack = forwardRef(function ScreenStack({children, style, onFinishTransitioning, pointerEvents, testID, nativeID}, ref) {
  const screens = React.Children.toArray(children).filter(Boolean);
  const keys = screens.map(s => s.key);
  const topKey = keys[keys.length - 1];
  const [size, setSize] = useState({w: 1920, h: 1080});
  const known = useRef({keys: [], elements: new Map()});
  // the transition, derived while rendering so the first frame already has the new screen off
  const [shown, setShown] = useState(topKey);
  const [t, setT] = useState(null); // {kind, key (moving), under, leaving (element, pops), progress, push}
  const [insets, setInsets] = useState({}); // key -> opaque header height
  const hosts = useRef(new Map()); // key -> header host (stable per screen)
  const screenProps = useRef(new Map()); // key -> its Screen's latest props
  const host = (key, index) => {
    let h = hosts.current.get(key);
    if (!h || h.index !== index) {
      h = {index, setInset: v => setInsets(m => (m[key] === v ? m : {...m, [key]: v})),
        register: p => screenProps.current.set(key, p),
        onBack: () => screenProps.current.get(key)?.onHeaderBackButtonClicked?.({nativeEvent: {}})};
      hosts.current.set(key, h);
    }
    return h;
  };
  // react-native-screens' lifecycle events to a screen, by key
  const send = (key, ...names) => {
    const p = screenProps.current.get(key);
    for (const n of names) p?.[n]?.({nativeEvent: {}});
  };
  if (shown !== topKey) {
    setShown(topKey);
    const prev = known.current;
    const prevTop = prev.keys[prev.keys.length - 1];
    let next = null;
    // the kind (the moving screen's stackAnimation) is known once its Screen has rendered: the
    // effect below sets it; until then a pushed screen stays invisible ('pending')
    if (prevTop != null && !prev.keys.includes(topKey)) { // push
      next = {kind: 'pending', key: topKey, under: prevTop, push: true};
    } else if (prevTop != null && !keys.includes(prevTop)) { // pop
      const leaving = prev.elements.get(prevTop);
      if (leaving) next = {kind: 'pending', key: prevTop, under: topKey, leaving, push: false};
    }
    if (next) next.progress = new Animated.Value(next.push ? 0 : 1);
    setT(next);
  }
  useEffect(() => {
    known.current = {keys, elements: new Map(screens.map(s => [s.key, s]))};
    for (const k of [...screenProps.current.keys()])
      if (!keys.includes(k) && k !== t?.key) { screenProps.current.delete(k); hosts.current.delete(k); }
  });
  useEffect(() => { send(topKey, 'onWillAppear', 'onAppear'); }, []); // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    if (!t) { onFinishTransitioning?.({nativeEvent: {}}); return; }
    if (t.kind === 'pending') {
      const kind = screenProps.current.get(t.key)?.stackAnimation ?? 'default';
      if (kind === 'none') {
        const appearing = t.push ? t.key : t.under, going = t.push ? t.under : t.key;
        send(going, 'onWillDisappear', 'onDisappear');
        send(appearing, 'onWillAppear', 'onAppear');
        setT(null);
      } else {
        setT({...t, kind});
      }
      return;
    }
    // push: the new screen appears over the one it covers; pop: the leaving one goes, uncovering
    const appearing = t.push ? t.key : t.under, going = t.push ? t.under : t.key;
    send(appearing, 'onWillAppear');
    send(going, 'onWillDisappear');
    const anim = Animated.timing(t.progress, {toValue: t.push ? 1 : 0, duration: DURATION, easing: Easing.out(Easing.cubic), useNativeDriver: false});
    anim.start(({finished}) => {
      if (!finished) return;
      // (a leaving screen stays until its shared elements have flown back)
      sharedFlights.whenDone(() => {
        send(going, 'onDisappear');
        send(appearing, 'onAppear');
        setT(cur => (cur === t ? null : cur));
      });
    });
    return () => anim.stop();
  }, [t]); // eslint-disable-line react-hooks/exhaustive-deps

  const list = t && !t.push ? [...screens, t.leaving] : screens;
  const top = screens.length - 1;
  return (
    <View ref={ref} style={style} pointerEvents={pointerEvents} testID={testID} nativeID={nativeID}
      onLayout={e => { const {width, height} = e.nativeEvent.layout; setSize({w: width, h: height}); }}>
      {list.map((screen, i) => {
        const leaving = t && !t.push && screen === t.leaving;
        const visible = i === top || leaving || (t && screen.key === t.under);
        const moving = t && screen.key === t.key && (leaving || t.push);
        return (
          <Animated.View key={screen.key} collapsable={false} pointerEvents={leaving ? 'none' : 'box-none'}
            style={[StyleSheet.absoluteFill, !visible && styles.hidden, moving && motion(t.kind, t.progress, size.w, size.h)]}>
            <View style={[StyleSheet.absoluteFill, insets[screen.key] > 0 && {top: insets[screen.key]}]} pointerEvents="box-none">
              <StackScreenContext.Provider value={screenContext(screen.key, leaving)}>
                <HeaderHostContext.Provider value={host(screen.key, i)}>{screen}</HeaderHostContext.Provider>
              </StackScreenContext.Provider>
            </View>
          </Animated.View>
        );
      })}
    </View>
  );
});

const styles = StyleSheet.create({hidden: {opacity: 0}});
// one context value per screen and state, so screens re-render only when theirs changes
const contexts = new Map();
function screenContext(key, leaving) {
  const k = `${leaving ? 1 : 0}${key}`;
  let c = contexts.get(k);
  if (!c) {
    c = {key, leaving};
    contexts.set(k, c);
    if (contexts.size > 200) contexts.delete(contexts.keys().next().value);
  }
  return c;
}

export default ScreenStack;
