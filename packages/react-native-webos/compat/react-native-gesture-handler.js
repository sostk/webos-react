// react-native-gesture-handler for webOS: the library's API (v3, with the v2 Gesture builder and
// the legacy handler components), for a TV, where there is no touch screen: input is the remote's
// OK key and the Magic Remote's pointer clicks.
//
//   - Tap and LongPress gestures (and TapGestureHandler / LongPressGestureHandler) fire from OK or
//     a pointer click on their view, which becomes focusable. numberOfTaps counts presses within
//     maxDelay. Their callbacks get the library's events, in the library's order.
//   - Pan, Pinch, Rotation, Fling, Hover, Manual and Native gestures never activate.
//   - The buttons and touchables are Pressables; ScrollView, FlatList, Switch, TextInput,
//     RefreshControl are React Native's own.
//
// Swapped in for 'react-native-gesture-handler' by react-native-webos/metro when bundling for webOS.
import React, {cloneElement, forwardRef, isValidElement, useEffect, useMemo, useRef, useState} from 'react';
import {
  FlatList as RNFlatList, Pressable as RNPressable,
  RefreshControl as RNRefreshControl, ScrollView as RNScrollView, Switch as RNSwitch, Text as RNText,
  TextInput as RNTextInput, TouchableHighlight as RNTouchableHighlight, TouchableOpacity as RNTouchableOpacity,
  TouchableWithoutFeedback as RNTouchableWithoutFeedback, View,
} from 'react-native';
import usePressability from 'react-native/Libraries/Pressability/usePressability';

// --- constants (as the library's) ---
export const State = {UNDETERMINED: 0, FAILED: 1, BEGAN: 2, CANCELLED: 3, ACTIVE: 4, END: 5};
export const Directions = {RIGHT: 1, LEFT: 2, UP: 4, DOWN: 8};
export const DiagonalDirections = {UP_RIGHT: 5, DOWN_RIGHT: 9, UP_LEFT: 6, DOWN_LEFT: 10};
export const PointerType = {TOUCH: 0, STYLUS: 1, MOUSE: 2, KEY: 3, OTHER: 4, 0: 'TOUCH', 1: 'STYLUS', 2: 'MOUSE', 3: 'KEY', 4: 'OTHER'};
export const MouseButton = {LEFT: 1, RIGHT: 2, MIDDLE: 4, BUTTON_4: 8, BUTTON_5: 16, ALL: 31};
export const HoverEffect = {NONE: 0, LIFT: 1, HIGHLIGHT: 2};

let nextHandlerTag = 1;

// --- gestures: {kind, config, callbacks} or {kind: 'compose', mode, gestures} ---
const CALLBACKS = new Set(['onBegin', 'onStart', 'onUpdate', 'onChange', 'onEnd', 'onFinalize', 'onActivate',
  'onDeactivate', 'onTouchesDown', 'onTouchesMove', 'onTouchesUp', 'onTouchesCancelled', 'onTouchesCancel']);

// v2: Gesture.Tap().numberOfTaps(2).onEnd(...): every setter records its value and returns the gesture
function builder(kind) {
  const g = {kind, config: {}, handlerTag: nextHandlerTag++, v3: false};
  const proxy = new Proxy(g, {
    get(target, prop) {
      if (prop in target || typeof prop !== 'string') return target[prop];
      if (prop === 'initialize' || prop === 'toGestureArray') return () => [proxy];
      return (...args) => { target.config[prop] = args.length > 1 ? args : args[0]; return proxy; };
    },
  });
  return proxy;
}
const compose = mode => (...gestures) => ({kind: 'compose', mode, gestures: gestures.flat()});

export const Gesture = {
  Tap: () => builder('tap'), LongPress: () => builder('longPress'), Pan: () => builder('pan'),
  Pinch: () => builder('pinch'), Rotation: () => builder('rotation'), Fling: () => builder('fling'),
  Hover: () => builder('hover'), Manual: () => builder('manual'), Native: () => builder('native'),
  ForceTouch: () => builder('forceTouch'),
  Race: compose('race'), Simultaneous: compose('simultaneous'), Exclusive: compose('exclusive'),
};

// v3: usePanGesture({...config, onActivate, ...}); config may be a shared value-free object
const hook = kind => config => useMemo(() => ({kind, config: config ?? {}, handlerTag: nextHandlerTag++, v3: true}),
  // the gesture follows its config, as the library's hooks do
  // eslint-disable-next-line react-hooks/exhaustive-deps
  [config]);
export const useTapGesture = hook('tap');
export const useLongPressGesture = hook('longPress');
export const usePanGesture = hook('pan');
export const usePinchGesture = hook('pinch');
export const useRotationGesture = hook('rotation');
export const useFlingGesture = hook('fling');
export const useHoverGesture = hook('hover');
export const useManualGesture = hook('manual');
export const useNativeGesture = hook('native');
export const useSimultaneousGestures = (...g) => useMemo(() => compose('simultaneous')(...g), g); // eslint-disable-line
export const useExclusiveGestures = (...g) => useMemo(() => compose('exclusive')(...g), g); // eslint-disable-line
export const useCompetingGestures = (...g) => useMemo(() => compose('race')(...g), g); // eslint-disable-line

export const GestureStateManager = {begin() {}, activate() {}, fail() {}, deactivate() {}, end() {}};

function flatten(gesture) {
  if (!gesture) return [];
  if (Array.isArray(gesture)) return gesture.flatMap(flatten);
  if (gesture.kind === 'compose') return gesture.gestures.flatMap(flatten);
  return [gesture];
}

const enabledOf = g => g.config.enabled !== false;

function eventFor(g, e, state) {
  const n = e?.nativeEvent ?? {};
  return {
    x: n.locationX ?? 0, y: n.locationY ?? 0, absoluteX: n.pageX ?? 0, absoluteY: n.pageY ?? 0,
    numberOfPointers: 1, pointerType: n.pageX === undefined ? PointerType.KEY : PointerType.MOUSE,
    state, handlerTag: g.handlerTag, duration: 0,
  };
}

// a tap or long press that happened: the gesture's callbacks, in the library's order
function fire(g, e) {
  const c = g.config;
  const call = (name, ...args) => (typeof c[name] === 'function' ? c[name](...args) : undefined);
  call('onBegin', eventFor(g, e, State.BEGAN));
  if (g.v3) {
    call('onActivate', eventFor(g, e, State.ACTIVE));
    call('onDeactivate', eventFor(g, e, State.END), true);
  } else {
    call('onStart', eventFor(g, e, State.ACTIVE));
    call('onEnd', eventFor(g, e, State.END), true);
  }
  call('onFinalize', eventFor(g, e, State.END), true);
}

// presses -> the tap gesture whose numberOfTaps they make (waiting maxDelay for more when a
// gesture wants more taps)
function useTaps(taps) {
  const count = useRef(0);
  const timer = useRef(null);
  useEffect(() => () => clearTimeout(timer.current), []);
  const most = taps.reduce((m, g) => Math.max(m, g.config.numberOfTaps ?? 1), 0);
  return e => {
    if (taps.length === 0) return;
    clearTimeout(timer.current);
    count.current += 1;
    const n = count.current;
    const matched = taps.filter(g => (g.config.numberOfTaps ?? 1) === n);
    const settle = () => { count.current = 0; matched.forEach(g => fire(g, e)); };
    if (n >= most) settle();
    else timer.current = setTimeout(settle, Math.max(...taps.map(g => g.config.maxDelay ?? 500)));
  };
}

// the child, focusable, with the press handlers merged into its props
function withPress(child, {onPress, onLongPress, delayLongPress, disabled}) {
  return <Pressed child={child} onPress={onPress} onLongPress={onLongPress} delayLongPress={delayLongPress} disabled={disabled} />;
}
function Pressed({child, onPress, onLongPress, delayLongPress, disabled}) {
  const handlers = usePressability(useMemo(() => ({
    disabled, onPress, onLongPress, delayLongPress, cancelable: true,
  }), [disabled, onPress, onLongPress, delayLongPress]));
  if (!isValidElement(child)) return child ?? null;
  const own = child.props;
  const merged = {...handlers};
  // the child's own handlers still run
  for (const k of Object.keys(handlers)) {
    if (typeof own[k] === 'function') merged[k] = (...a) => { own[k](...a); return handlers[k](...a); };
  }
  return cloneElement(child, {...merged, focusable: own.focusable ?? !disabled, accessible: own.accessible ?? true});
}

export function GestureDetector({gesture, children}) {
  const all = flatten(gesture).filter(enabledOf);
  const taps = all.filter(g => g.kind === 'tap');
  const longPresses = all.filter(g => g.kind === 'longPress');
  const onTap = useTaps(taps);
  if (taps.length === 0 && longPresses.length === 0) return children;
  const minDuration = longPresses.reduce((m, g) => Math.min(m, g.config.minDuration ?? g.config.minDurationMs ?? 500), 500);
  return withPress(React.Children.only(children), {
    onPress: taps.length ? onTap : undefined,
    onLongPress: longPresses.length ? e => longPresses.forEach(g => fire(g, e)) : undefined,
    delayLongPress: minDuration,
  });
}
export const InterceptingGestureDetector = GestureDetector;
export const VirtualGestureDetector = ({children}) => children ?? null;

// --- legacy handler components ---
function stateEvents(props, e, extra) {
  const base = {...eventFor({handlerTag: props.__tag}, e, State.BEGAN), ...extra};
  props.onHandlerStateChange?.({nativeEvent: {...base, state: State.BEGAN, oldState: State.UNDETERMINED}});
  props.onHandlerStateChange?.({nativeEvent: {...base, state: State.ACTIVE, oldState: State.BEGAN}});
  props.onGestureEvent?.({nativeEvent: {...base, state: State.ACTIVE}});
  props.onHandlerStateChange?.({nativeEvent: {...base, state: State.END, oldState: State.ACTIVE}});
}
export function TapGestureHandler(props) {
  const tag = useRef(nextHandlerTag++).current;
  const gesture = useMemo(() => ({kind: 'tap', handlerTag: tag, v3: true, config: {
    numberOfTaps: props.numberOfTaps ?? 1, maxDelay: props.maxDelayMs ?? 500,
    onFinalize: (e) => stateEvents({...props, __tag: tag}, null, e),
  }}), [props, tag]);
  if (props.enabled === false) return props.children;
  return <GestureDetector gesture={gesture}>{props.children}</GestureDetector>;
}
export function LongPressGestureHandler(props) {
  if (props.enabled === false) return props.children;
  return withPress(React.Children.only(props.children), {
    onLongPress: e => stateEvents(props, e), delayLongPress: props.minDurationMs ?? 500,
  });
}
const Passthrough = ({children}) => children ?? null;
export const PanGestureHandler = Passthrough;
export const PinchGestureHandler = Passthrough;
export const RotationGestureHandler = Passthrough;
export const FlingGestureHandler = Passthrough;
export const ForceTouchGestureHandler = Passthrough;
export const NativeViewGestureHandler = Passthrough;

// --- root ---
export const GestureHandlerRootView = forwardRef(function GestureHandlerRootView({unstable_forceActive, ...props}, ref) {
  return <View ref={ref} {...props} />;
});
export function gestureHandlerRootHOC(Component, containerStyles) {
  const Wrapped = props => (
    <GestureHandlerRootView style={[{flex: 1}, containerStyles]}><Component {...props} /></GestureHandlerRootView>
  );
  Wrapped.displayName = `gestureHandlerRootHOC(${Component.displayName || Component.name || 'Component'})`;
  return Wrapped;
}

// --- buttons: Pressables ---
// BaseButton: onPress(pointerInside), onLongPress, onActiveStateChange(active)
export const BaseButton = forwardRef(function BaseButton(
  {onPress, onLongPress, onActiveStateChange, delayLongPress = 600, enabled = true, style, children, rippleColor,
    exclusive, underlayColor, activeOpacity, testOnly_onPress, ...rest}, ref) {
  return (
    <RNPressable ref={ref} {...rest} disabled={!enabled} delayLongPress={delayLongPress}
                 onPress={onPress ? () => onPress(true) : undefined}
                 onLongPress={onLongPress}
                 onPressIn={() => onActiveStateChange?.(true)} onPressOut={() => onActiveStateChange?.(false)}
                 style={style}>
      {children}
    </RNPressable>
  );
});
export const RawButton = BaseButton;
// RectButton: an underlay while pressed (as the library: underlayColor, at activeOpacity)
export const RectButton = forwardRef(function RectButton({underlayColor = 'black', activeOpacity = 0.105, children, style, ...props}, ref) {
  const [active, setActive] = useState(false);
  return (
    <BaseButton ref={ref} {...props} style={style}
                onActiveStateChange={a => { setActive(a); props.onActiveStateChange?.(a); }}>
      <View pointerEvents="none" style={{position: 'absolute', left: 0, right: 0, top: 0, bottom: 0,
        backgroundColor: underlayColor, opacity: active ? activeOpacity : 0}} />
      {children}
    </BaseButton>
  );
});
// BorderlessButton: fades while pressed
export const BorderlessButton = forwardRef(function BorderlessButton({activeOpacity = 0.3, style, ...props}, ref) {
  const [active, setActive] = useState(false);
  return (
    <BaseButton ref={ref} {...props} style={[style, active && {opacity: activeOpacity}]}
                onActiveStateChange={a => { setActive(a); props.onActiveStateChange?.(a); }} />
  );
});
export const Touchable = RNPressable;
export const Pressable = RNPressable;
export const LegacyPressable = RNPressable;
export const LegacyBaseButton = BaseButton;
export const LegacyRawButton = RawButton;
export const LegacyRectButton = RectButton;
export const LegacyBorderlessButton = BorderlessButton;

// --- React Native's own components ---
export const ScrollView = RNScrollView;
export const FlatList = RNFlatList;
export const Switch = RNSwitch;
export const TextInput = RNTextInput;
export const RefreshControl = RNRefreshControl;
export const LegacyScrollView = RNScrollView;
export const LegacyFlatList = RNFlatList;
export const LegacySwitch = RNSwitch;
export const LegacyTextInput = RNTextInput;
export const LegacyRefreshControl = RNRefreshControl;
export {default as LegacyDrawerLayoutAndroid} from './ReanimatedDrawerLayout';
export const LegacyText = RNText;
export const TouchableHighlight = RNTouchableHighlight;
export const TouchableOpacity = RNTouchableOpacity;
export const TouchableWithoutFeedback = RNTouchableWithoutFeedback;
export const TouchableNativeFeedback = RNTouchableOpacity;

export const createNativeWrapper = Component => Component;
export const legacy_createNativeWrapper = createNativeWrapper;

// leftovers of older versions that apps still import
export const enableExperimentalWebImplementation = () => {};
export const enableLegacyWebImplementation = () => {};
