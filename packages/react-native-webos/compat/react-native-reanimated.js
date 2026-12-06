// react-native-reanimated on webOS, without its native half. Reanimated runs worklets on a second
// JavaScript runtime on the UI thread (react-native-worklets); on a TV, driven by remote keys,
// that is not worth its memory, so this implements the same API on the JS thread instead:
// shared values animate in requestAnimationFrame, and Animated components apply each frame's
// animated styles and props with setNativeProps (layout props included: they lay out again).
//
// Supported: useSharedValue/makeMutable, useDerivedValue, useAnimatedStyle and useAnimatedProps
// (also with withTiming(...) etc. as style values), shared values inline in styles,
// useAnimatedReaction, useAnimatedRef, useAnimatedScrollHandler, useScrollOffset,
// useFrameCallback, withTiming, withSpring, withDecay, withDelay, withSequence, withRepeat,
// withClamp, cancelAnimation, defineAnimation, interpolate, interpolateColor, Easing, measure,
// scrollTo, setNativeProps, runOnJS/runOnUI.
// Layout animations: entering, exiting and layout (transitions) with Reanimated's own builders
// (FadeIn, SlideOutLeft, Keyframe, LinearTransition...: its lib/module files, their animation
// imports swapped for this file's by react-native-webos/metro), played as below (see
// "Layout animations"). Not: shared element transitions.
'use strict';
import React, {forwardRef, useCallback, useContext, useEffect, useLayoutEffect, useRef, useState} from 'react';
import {sharedFlights, StackScreenContext} from './react-native-screens/context';
import {
  Dimensions,
  StyleSheet,
  Easing as RNEasing,
  FlatList as RNFlatList,
  Image as RNImage,
  PlatformColor,
  ScrollView as RNScrollView,
  Text as RNText,
  View as RNView,
  processColor,
} from 'react-native';

const now = () => (global.performance?.now ? global.performance.now() : Date.now());

// ---------------------------------------------------------------------------------------------
// Frames: animations step, then mappers (derived values, animated styles) run, then views apply

const runners = new Map(); // shared value -> running animation
const frameCallbacks = new Set();
const dirtyMappers = new Set();
const dirtyViews = new Set();
let frameRequested = false;

function requestFrame() {
  if (frameRequested) return;
  frameRequested = true;
  requestAnimationFrame(runFrame);
}

function runFrame() {
  frameRequested = false;
  const t = now();
  for (const cb of [...frameCallbacks]) cb(t);
  for (const [sv, r] of [...runners]) {
    if (runners.get(sv) !== r) continue;
    const done = r.step(t);
    sv._set(r.value);
    if (done) {
      runners.delete(sv);
      r.callback?.(true, r.value);
    }
  }
  flush();
  if (runners.size || frameCallbacks.size) requestFrame();
}

function flush() {
  for (let pass = 0; dirtyMappers.size && pass < 16; pass++) {
    const list = [...dirtyMappers];
    dirtyMappers.clear();
    for (const m of list) m.flush();
  }
  const views = [...dirtyViews];
  dirtyViews.clear();
  for (const v of views) v.apply();
}

// ---------------------------------------------------------------------------------------------
// Shared values

let tracking = null; // the set of shared values the running mapper reads

class SharedValue {
  constructor(value) {
    this._value = value;
    this._listeners = new Set();
    this._named = new Map();
    this._isReanimatedSharedValue = true;
  }
  get value() {
    if (tracking) tracking.add(this);
    return this._value;
  }
  set value(v) {
    if (isAnimation(v)) {
      startAnimation(this, v);
    } else {
      cancelAnimation(this);
      this._set(v);
    }
  }
  get() {
    return this.value;
  }
  set(v) {
    this.value = typeof v === 'function' ? v(this._value) : v;
  }
  modify(modifier, forceUpdate = true) {
    const v = modifier ? modifier(this._value) : this._value;
    const next = v === undefined ? this._value : v;
    if (Object.is(next, this._value) && forceUpdate) this._notify();
    else this.value = next;
  }
  addListener(id, listener) {
    const fn = () => listener(this._value);
    this._named.set(id, fn);
    this._listeners.add(fn);
  }
  removeListener(id) {
    const fn = this._named.get(id);
    if (fn) this._listeners.delete(fn);
    this._named.delete(id);
  }
  _set(v) {
    if (Object.is(v, this._value)) return;
    this._value = v;
    this._notify();
  }
  _notify() {
    for (const l of [...this._listeners]) l();
  }
}

export function makeMutable(value) {
  return new SharedValue(value);
}
export const isSharedValue = v => v instanceof SharedValue;

// a function of shared values, run again (at the next frame) when one it read changes
class Mapper {
  constructor(fn, onResult) {
    this.fn = fn;
    this.onResult = onResult;
    this.deps = new Set();
    this.onChange = () => this.schedule();
    this.stopped = false;
  }
  run() {
    const outer = tracking;
    const read = new Set();
    tracking = read;
    let result;
    try {
      result = this.fn();
    } finally {
      tracking = outer;
    }
    for (const d of this.deps) if (!read.has(d)) d._listeners.delete(this.onChange);
    if (!this.stopped) for (const d of read) d._listeners.add(this.onChange);
    this.deps = read;
    return result;
  }
  schedule() {
    if (this.stopped) return;
    dirtyMappers.add(this);
    requestFrame();
  }
  flush() {
    if (!this.stopped) this.onResult(this.run());
  }
  start() {
    if (!this.stopped) return;
    this.stopped = false;
    this.schedule();
  }
  stop() {
    this.stopped = true;
    for (const d of this.deps) d._listeners.delete(this.onChange);
    this.deps = new Set();
    dirtyMappers.delete(this);
  }
}

// ---------------------------------------------------------------------------------------------
// Animations: descriptions (withTiming...) started on a shared value as runners

const ANIM = Symbol('rnwAnimation');
const isAnimation = v =>
  v != null && typeof v === 'object' && (v[ANIM] || (typeof v.onFrame === 'function' && typeof v.onStart === 'function'));

function colorChannels(c) {
  const n = processColor(c);
  if (typeof n !== 'number') return null;
  return [(n >> 16) & 255, (n >> 8) & 255, n & 255, ((n >>> 24) & 255) / 255];
}
const rgba = ([r, g, b, a]) => `rgba(${Math.round(r)}, ${Math.round(g)}, ${Math.round(b)}, ${Math.round(a * 1000) / 1000})`;

// interpolates between from and to (numbers or colours) by p (0..1, may overshoot for springs)
function unitOf(v) {
  const m = typeof v === 'string' && /^\s*(-?[\d.]+(?:e-?\d+)?)\s*(deg|rad|%|px)\s*$/.exec(v);
  return m ? {n: parseFloat(m[1]), unit: m[2]} : null;
}
function lerper(from, to) {
  if (typeof to === 'number') {
    const a = typeof from === 'number' ? from : to;
    return p => a + (to - a) * p;
  }
  const ca = colorChannels(from), cb = colorChannels(to);
  if (ca && cb) return p => rgba(ca.map((x, i) => x + (cb[i] - x) * p).map((x, i) => (i < 3 ? Math.max(0, Math.min(255, x)) : Math.max(0, Math.min(1, x)))));
  // numbers with a unit ('90deg', '1.5rad', '50%'): in the unit of `to` (deg and rad convert)
  const ua = unitOf(from), ub = unitOf(to);
  if (ua && ub) {
    const a = ua.unit === ub.unit ? ua.n : ua.unit === 'deg' && ub.unit === 'rad' ? ua.n * Math.PI / 180
      : ua.unit === 'rad' && ub.unit === 'deg' ? ua.n * 180 / Math.PI : null;
    if (a != null) return p => `${a + (ub.n - a) * p}${ub.unit}`;
  }
  return p => (p >= 1 ? to : from);
}

function easingOf(e) {
  if (!e) return RNEasing.inOut(RNEasing.quad);
  if (typeof e === 'function') return e;
  if (typeof e.factory === 'function') return e.factory();
  return RNEasing.inOut(RNEasing.quad);
}

function anim(kind, fields) {
  return {[ANIM]: true, kind, ...fields};
}
export function withTiming(toValue, config, callback) {
  return anim('timing', {toValue, config: config ?? {}, callback});
}
export function withSpring(toValue, config, callback) {
  return anim('spring', {toValue, config: config ?? {}, callback});
}
export function withDecay(config, callback) {
  return anim('decay', {config: config ?? {}, callback});
}
export function withDelay(delayMs, animation, reduceMotion) {
  return anim('delay', {delayMs, child: animation});
}
export function withSequence(...animations) {
  if (animations.length && !isAnimation(animations[0]) && typeof animations[0] === 'string') animations.shift(); // reduceMotion
  return anim('sequence', {children: animations});
}
export function withRepeat(animation, numberOfReps = 2, reverse = false, callback) {
  return anim('repeat', {child: animation, numberOfReps, reverse, callback});
}
export function withClamp(config, animation) {
  return anim('clamp', {child: animation, min: config?.min, max: config?.max});
}
export function defineAnimation(starting, factory) {
  return factory();
}

// the same animation with another target (withRepeat's reverse)
function retarget(a, to) {
  if (!a?.[ANIM]) return a;
  if (a.kind === 'timing' || a.kind === 'spring') return {...a, toValue: to};
  if (a.kind === 'delay' || a.kind === 'clamp') return {...a, child: retarget(a.child, to)};
  return a;
}

const SPRING = {damping: 120, mass: 4, stiffness: 900, overshootClamping: false, velocity: 0};

function makeRunner(a, from, t0) {
  if (!a?.[ANIM]) {
    // a custom animation (defineAnimation): reanimated's onStart / onFrame protocol
    const r = {value: from, callback: a.callback};
    a.current = from;
    a.onStart(a, from, t0, undefined);
    r.step = t => {
      const done = a.onFrame(a, t);
      r.value = a.current;
      return done;
    };
    return r;
  }
  const r = {value: from, callback: a.callback};
  switch (a.kind) {
    case 'timing': {
      const duration = a.config.duration ?? 300;
      const ease = easingOf(a.config.easing);
      const at = lerper(from, a.toValue);
      r.step = t => {
        const p = duration > 0 ? Math.min(1, (t - t0) / duration) : 1;
        r.value = at(ease(p));
        return p >= 1;
      };
      return r;
    }
    case 'spring': {
      const c = a.config;
      let {damping, mass, stiffness} = SPRING;
      if (c.duration != null || c.dampingRatio != null) {
        // by duration: settled (within ~2%) after it, at that damping ratio
        const ratio = c.dampingRatio ?? 1, seconds = (c.duration ?? 550) / 1000;
        mass = 1;
        const w0 = 4 / (Math.max(0.1, Math.min(1, ratio)) * seconds);
        stiffness = w0 * w0;
        damping = 2 * ratio * Math.sqrt(stiffness * mass);
      } else {
        damping = c.damping ?? damping;
        mass = c.mass ?? mass;
        stiffness = c.stiffness ?? stiffness;
      }
      const numeric = typeof a.toValue === 'number';
      const start = numeric ? (typeof from === 'number' ? from : a.toValue) : 0;
      const target = numeric ? a.toValue : 1;
      const at = numeric ? x => x : lerper(from, a.toValue);
      const span = Math.max(1e-3, Math.abs(target - start));
      let x = start, v = c.velocity ?? 0, last = t0;
      r.step = t => {
        let dt = Math.min(0.1, (t - last) / 1000);
        last = t;
        for (; dt > 0; dt -= 0.002) { // semi-implicit Euler in 2 ms steps
          const h = Math.min(0.002, dt);
          v += ((-stiffness * (x - target) - damping * v) / mass) * h;
          x += v * h;
        }
        let done = Math.abs(x - target) < span * 0.002 && Math.abs(v) < span * 0.02;
        if (c.overshootClamping && (start < target ? x >= target : x <= target)) done = true;
        if (done) x = target;
        if (c.clamp) x = Math.max(c.clamp.min ?? -Infinity, Math.min(c.clamp.max ?? Infinity, x));
        r.value = at(x);
        return done;
      };
      return r;
    }
    case 'decay': {
      const c = a.config;
      const deceleration = c.deceleration ?? 0.998;
      let x = typeof from === 'number' ? from : 0, v = c.velocity ?? 0, last = t0;
      const [lo, hi] = c.clamp ?? [-Infinity, Infinity];
      r.step = t => {
        const ms = Math.min(100, t - last);
        last = t;
        x += (v * ms) / 1000;
        v *= Math.pow(deceleration, ms);
        let done = Math.abs(v) < 1;
        if (x < lo || x > hi) {
          x = Math.max(lo, Math.min(hi, x));
          done = true;
        }
        r.value = x;
        return done;
      };
      return r;
    }
    case 'delay': {
      let child = null;
      r.step = t => {
        if (t - t0 < a.delayMs) return false;
        if (!child) child = startChild(a.child, r.value, t);
        const done = child.step(t);
        r.value = child.value;
        if (done) child.callback?.(true, child.value);
        return done;
      };
      return r;
    }
    case 'sequence': {
      let i = 0, child = null;
      r.step = t => {
        for (;;) {
          if (i >= a.children.length) return true;
          if (!child) child = startChild(a.children[i], r.value, t);
          const done = child.step(t);
          r.value = child.value;
          if (!done) return false;
          child.callback?.(true, child.value);
          child = null;
          i++;
        }
      };
      return r;
    }
    case 'repeat': {
      let n = 0, child = null;
      const first = from;
      let reversed = false;
      r.step = t => {
        if (!child) child = startChild(reversed ? retarget(a.child, first) : a.child, r.value, t);
        const done = child.step(t);
        r.value = child.value;
        if (!done) return false;
        child.callback?.(true, child.value);
        child = null;
        n++;
        if (a.numberOfReps > 0 && n >= a.numberOfReps) return true;
        if (a.reverse) reversed = !reversed;
        else r.value = first; // start over from the beginning
        return false;
      };
      return r;
    }
    case 'clamp': {
      const child = startChild(a.child, from, t0);
      r.step = t => {
        const done = child.step(t);
        r.value = typeof child.value === 'number' ? Math.max(a.min ?? -Infinity, Math.min(a.max ?? Infinity, child.value)) : child.value;
        return done;
      };
      return r;
    }
  }
  r.step = () => true;
  return r;
}
const startChild = (a, from, t) => (isAnimation(a) ? makeRunner(a, from, t) : {value: a, step: () => true});

function startAnimation(sv, a) {
  cancelAnimation(sv);
  const runner = makeRunner(a, sv._value, now());
  runners.set(sv, runner);
  requestFrame();
}

export function cancelAnimation(sv) {
  const r = sv && runners.get(sv);
  if (!r) return;
  runners.delete(sv);
  r.callback?.(false, r.value);
}

// ---------------------------------------------------------------------------------------------
// Hooks

export function useSharedValue(initial) {
  const [sv] = useState(() => makeMutable(initial));
  useEffect(() => () => cancelAnimation(sv), [sv]);
  return sv;
}

// a mapper owned by a component: created once, stopped while unmounted
function useMapper(fn, onResult) {
  const ref = useRef(null);
  if (!ref.current) ref.current = new Mapper(fn, onResult);
  ref.current.fn = fn;
  ref.current.onResult = onResult;
  useEffect(() => {
    const m = ref.current;
    m.start();
    return () => m.stop();
  }, []);
  return ref.current;
}

export function useDerivedValue(updater, deps) {
  const sv = useSharedValue(undefined);
  const m = useMapper(updater, v => sv._set(v));
  sv._value = m.run(); // current for this render (the mapper keeps it so afterwards)
  return sv;
}

// What useAnimatedStyle / useAnimatedProps return: the current values (style or props) of an
// updater, with animations among its values played on shared values of their own.
class AnimatedValues {
  constructor() {
    this.result = {};
    this.keyed = new Map(); // "opacity" or "transform.0.translateX" -> {sv, spec}
    this.views = new Set();
    this.version = 0;
  }
  // fromRender: the component renders these values itself (no setNativeProps needed)
  update(result, fromRender = false) {
    const before = this.current(); // a plain value that becomes an animation animates from it
    this.result = result ?? {};
    const seen = new Set();
    const visit = (value, key) => {
      if (!isAnimation(value)) return;
      seen.add(key);
      let k = this.keyed.get(key);
      if (!k) {
        const parts = key.split('.');
        const old = parts.length === 3 ? before.transform?.[+parts[1]]?.[parts[2]] : before[key];
        const known = old !== undefined && !isAnimation(old);
        k = {sv: makeMutable(known ? old : finalValue(value)), spec: specKey(value)};
        k.sv._listeners.add(() => this.changed());
        this.keyed.set(key, k);
        if (known) k.sv.value = value; // else the first value is where the animation ends
        return;
      }
      const s = specKey(value);
      if (s === k.spec && runners.has(k.sv)) return; // the same animation, still running
      k.spec = s;
      k.sv.value = value;
    };
    for (const [key, value] of Object.entries(this.result)) {
      if (key === 'transform' && Array.isArray(value)) value.forEach((entry, i) => entry && Object.entries(entry).forEach(([p, v]) => visit(v, `transform.${i}.${p}`)));
      else visit(value, key);
    }
    for (const [key, k] of this.keyed) if (!seen.has(key)) { cancelAnimation(k.sv); this.keyed.delete(key); }
    this.changed(fromRender);
  }
  changed(fromRender = false) {
    this.version++;
    if (!fromRender) for (const v of this.views) v.markDirty();
  }
  current() {
    const out = {};
    for (const [key, value] of Object.entries(this.result)) {
      if (key === 'transform' && Array.isArray(value)) {
        out.transform = value.map((entry, i) => {
          if (!entry) return entry;
          const e = {};
          for (const [p, v] of Object.entries(entry)) e[p] = this.keyed.has(`transform.${i}.${p}`) ? this.keyed.get(`transform.${i}.${p}`).sv._value : v;
          return e;
        });
      } else {
        out[key] = this.keyed.has(key) ? this.keyed.get(key).sv._value : value;
      }
    }
    return out;
  }
}

function finalValue(a) {
  if (!a?.[ANIM]) return a?.current;
  switch (a.kind) {
    case 'timing':
    case 'spring':
      return a.toValue;
    case 'delay':
    case 'clamp':
    case 'repeat':
      return finalValue(a.child);
    case 'sequence':
      return finalValue(a.children[a.children.length - 1]);
    default:
      return undefined;
  }
}
function specKey(a) {
  try {
    return JSON.stringify(a, (k, v) => (typeof v === 'function' ? 'fn' : v));
  } catch {
    return String(Math.random());
  }
}

function useAnimatedValues(updater, kind) {
  const [values] = useState(() => {
    const v = new AnimatedValues();
    v.kind = kind;
    return v;
  });
  const m = useMapper(updater, result => values.update(result));
  values.update(m.run(), true);
  useEffect(() => () => values.keyed.forEach(k => cancelAnimation(k.sv)), [values]);
  return values;
}

export function useAnimatedStyle(updater, deps) {
  return useAnimatedValues(updater, 'style');
}
export function useAnimatedProps(updater, deps, adapters) {
  return useAnimatedValues(updater, 'props');
}

export function useAnimatedReaction(prepare, react, deps) {
  const prev = useRef(null);
  const reactRef = useRef(react);
  reactRef.current = react;
  const m = useMapper(prepare, value => {
    if (Object.is(value, prev.current)) return;
    const old = prev.current;
    prev.current = value;
    reactRef.current(value, old);
  });
  useEffect(() => m.schedule(), [m]);
}

export function useFrameCallback(callback, autostart = true) {
  const cbRef = useRef(callback);
  cbRef.current = callback;
  const [frame] = useState(() => {
    let first = null, last = null;
    const f = {
      callbackId: Math.floor(Math.random() * 1e9),
      isActive: false,
      tick: t => {
        if (first == null) first = t;
        cbRef.current({timestamp: t, timeSincePreviousFrame: last == null ? null : t - last, timeSinceFirstFrame: t - first});
        last = t;
      },
      setActive(active) {
        if (active === f.isActive) return;
        f.isActive = active;
        if (active) {
          first = last = null;
          frameCallbacks.add(f.tick);
          requestFrame();
        } else {
          frameCallbacks.delete(f.tick);
        }
      },
    };
    return f;
  });
  useEffect(() => {
    if (autostart) frame.setActive(true);
    return () => frame.setActive(false);
  }, [frame, autostart]);
  return frame;
}

export function useTimestamp() {
  const sv = useSharedValue(now());
  useFrameCallback(({timestamp}) => sv._set(timestamp));
  return sv;
}

export function useAnimatedRef() {
  const [ref] = useState(() => {
    const r = instance => {
      r.current = instance;
    };
    r.current = null;
    r.__rnwAnimatedRef = true;
    r.scrollListeners = new Set();
    r.getTag = () => r.current?.__nativeTag ?? null;
    return r;
  });
  return ref;
}

export function useScrollOffset(animatedRef, providedOffset) {
  const own = useSharedValue(0);
  const offset = providedOffset ?? own;
  useEffect(() => {
    if (!animatedRef?.scrollListeners) return;
    const l = e => {
      const o = e.contentOffset ?? {};
      offset.value = Math.abs(o.y ?? 0) > Math.abs(o.x ?? 0) || o.x == null ? o.y ?? 0 : o.x;
    };
    animatedRef.scrollListeners.add(l);
    return () => animatedRef.scrollListeners.delete(l);
  }, [animatedRef, offset]);
  return offset;
}
export const useScrollViewOffset = useScrollOffset;

const SCROLL_EVENTS = {
  onScroll: 'onScroll',
  onBeginDrag: 'onScrollBeginDrag',
  onEndDrag: 'onScrollEndDrag',
  onMomentumBegin: 'onMomentumScrollBegin',
  onMomentumEnd: 'onMomentumScrollEnd',
};
export function useAnimatedScrollHandler(handlers, deps) {
  const h = typeof handlers === 'function' ? {onScroll: handlers} : handlers ?? {};
  const hRef = useRef(h);
  hRef.current = h;
  const [handler] = useState(() => {
    const ctx = {};
    const fn = e => hRef.current.onScroll?.(e?.nativeEvent ?? e, ctx);
    fn.__rnwScrollHandler = true;
    fn.props = {};
    for (const [name, prop] of Object.entries(SCROLL_EVENTS)) fn.props[prop] = e => hRef.current[name]?.(e?.nativeEvent ?? e, ctx);
    return fn;
  });
  return handler;
}

export function useEvent(handler, eventNames, rebuild) {
  const ref = useRef(handler);
  ref.current = handler;
  return useCallback(e => ref.current(e?.nativeEvent ?? e), []);
}
export function useHandler(handlers, deps) {
  const ctx = useRef({}).current;
  return {context: ctx, doDependenciesDiffer: true, useWeb: false};
}
export function useComposedEventHandler(handlers) {
  return useCallback(e => handlers.forEach(h => h?.(e)), [handlers]);
}

export function useAnimatedKeyboard() {
  const [k] = useState(() => ({height: makeMutable(0), state: makeMutable(0)}));
  return k;
}
export function useAnimatedSensor(sensorType, config) {
  const [s] = useState(() => ({sensor: makeMutable({x: 0, y: 0, z: 0, qw: 1, qx: 0, qy: 0, qz: 0, yaw: 0, pitch: 0, roll: 0, interfaceOrientation: 0}), unregister() {}, isAvailable: false, config: config ?? {}}));
  return s;
}
export const useReducedMotion = () => false;

// ---------------------------------------------------------------------------------------------
// Animated components

const LAYOUT_PROPS = ['entering', 'exiting', 'layout', 'sharedTransitionTag', 'sharedTransitionStyle', 'sharedTransition', 'itemLayoutAnimation'];

// a style with shared values inline ({opacity: sv}, {transform: [{translateX: sv}]})
function hasInlineValues(s) {
  if (!s || typeof s !== 'object' || s instanceof AnimatedValues) return false;
  for (const [k, v] of Object.entries(s)) {
    if (isSharedValue(v)) return true;
    if (k === 'transform' && Array.isArray(v) && v.some(e => e && Object.values(e).some(isSharedValue))) return true;
  }
  return false;
}
function readInline(s) {
  const out = {};
  for (const [k, v] of Object.entries(s)) {
    if (k === 'transform' && Array.isArray(v)) out.transform = v.map(e => (e ? Object.fromEntries(Object.entries(e).map(([p, x]) => [p, isSharedValue(x) ? x.value : x])) : e));
    else out[k] = isSharedValue(v) ? v.value : v;
  }
  return out;
}

export function createAnimatedComponent(Component, options) {
  const AnimatedComponent = forwardRef((props, outerRef) => {
    const host = useRef(null);
    const [view] = useState(() => ({
      host,
      styles: [],      // AnimatedValues in this render's style, in order
      animatedProps: null,
      inline: null,    // a mapper for shared values inline in the style
      inlineValues: null,
      seen: new Map(), // AnimatedValues -> version rendered
      markDirty() {
        dirtyViews.add(view);
        requestFrame();
      },
      apply() {
        const node = host.current;
        if (!node?.setNativeProps) return;
        const style = Object.assign({}, ...view.styles.map(v => v.current()), ...activeMotions(view).map(m => m.current()));
        if (Object.keys(style).length) node.setNativeProps({style});
        if (view.animatedProps) node.setNativeProps(view.animatedProps.current());
      },
    }));

    const rest = {...props};
    for (const p of LAYOUT_PROPS) delete rest[p];
    view.props = props;
    const screen = useContext(StackScreenContext);
    view.screen = screen;
    // a view that leaves with an animation keeps its children with it: React Native flattens a
    // view that only paints into its parent (its children then siblings), and the runtime keeps
    // what the removed view holds
    if (props.exiting) rest.collapsable = false;
    const animatedProps = rest.animatedProps;
    delete rest.animatedProps;

    // the style as rendered now: animated parts at their current values
    const styles = [];
    const inlineParts = [];
    const resolve = s => {
      if (Array.isArray(s)) return s.map(resolve);
      if (s instanceof AnimatedValues) {
        styles.push(s);
        return s.current();
      }
      if (hasInlineValues(s)) {
        inlineParts.push(s);
        return readInline(s);
      }
      return s;
    };
    if ('style' in rest) rest.style = resolve(rest.style);
    // layout animations: an entering one from the first render (its initial values, the view not
    // laid out yet: estimated), a transition while one plays; above the style
    if (props.entering && !view.mounted && !view.entering) view.entering = makeMotion(props.entering, 'entering', view);
    view.baseStyle = rest.style;
    const motions = activeMotions(view);
    if (motions.length) rest.style = [rest.style, ...motions.map(m => m.current())];
    if (props.layout) { // transitions: from where it was to where it is laid out now
      const own = rest.onLayout;
      rest.onLayout = e => {
        layoutChanged(view, host.current);
        own?.(e);
      };
    }
    if (inlineParts.length) {
      const inlineValues = new AnimatedValues();
      if (!view.inline) view.inline = new Mapper(() => {}, () => {});
      view.inline.fn = () => Object.assign({}, ...inlineParts.map(readInline));
      view.inline.onResult = r => inlineValues.update(r);
      inlineValues.result = view.inline.run();
      styles.push(inlineValues);
      view.inlineValues = inlineValues;
    } else if (view.inline) {
      view.inline.stop();
      view.inline = null;
    }
    view.styles = styles;
    view.animatedProps = animatedProps instanceof AnimatedValues ? animatedProps : null;
    if (view.animatedProps) Object.assign(rest, view.animatedProps.current());
    const rendered = new Map([...styles, ...(view.animatedProps ? [view.animatedProps] : [])].map(v => [v, v.version]));

    // scroll handlers from useAnimatedScrollHandler, and useScrollOffset on an animated ref
    const scroll = rest.onScroll?.__rnwScrollHandler ? rest.onScroll : null;
    if (scroll) {
      for (const [prop, fn] of Object.entries(scroll.props)) {
        const own = props[prop] && prop !== 'onScroll' ? props[prop] : null;
        rest[prop] = own ? e => { fn(e); own(e); } : fn;
      }
      rest.scrollEventThrottle = rest.scrollEventThrottle ?? 16;
    }
    if (outerRef?.scrollListeners) {
      const inner = rest.onScroll;
      rest.onScroll = e => {
        outerRef.scrollListeners.forEach(l => l(e.nativeEvent));
        inner?.(e);
      };
      rest.scrollEventThrottle = rest.scrollEventThrottle ?? 16;
    }

    useLayoutEffect(() => {
      const all = [...rendered.keys()];
      all.forEach(v => v.views.add(view));
      // changed between this render and now: apply at the next frame
      if (all.some(v => v.version !== rendered.get(v))) view.markDirty();
      return () => all.forEach(v => v.views.delete(view));
    });
    // layout animations: entering starts once the view is laid out; exiting is played on the view
    // the runtime keeps on screen after React removes it (marked here, while `exiting` is set)
    useLayoutEffect(() => {
      view.mounted = true;
      const m = view.entering;
      if (m && !m.started) {
        const f = measureNode(host.current);
        if (f) m.begin(f, null);
        else m.stop();
      }
      if (props.layout) view.frame = measureNode(host.current);
      if (props.sharedTransitionTag != null) sharedMounted(view);
    }, []);
    // a pop takes this view's screen away: it flies back to its counterpart under it
    const leaving = !!screen?.leaving;
    useLayoutEffect(() => {
      if (leaving && view.props.sharedTransitionTag != null) sharedLeaving(view);
    }, [leaving]);
    const exiting = !!props.exiting;
    useLayoutEffect(() => {
      if (exiting) command(nodeOf(host.current), 'rnwExiting', [true]);
      else if (view.markedExiting) command(nodeOf(host.current), 'rnwExiting', [false]);
      view.markedExiting = exiting;
    }, [exiting]);
    useLayoutEffect(() => () => {
      view.entering?.stop();
      view.layout?.stop();
      sharedUnmounted(view);
      if (view.markedExiting && view.props.exiting) playExiting(view.props.exiting, host.current);
    }, []);
    useEffect(() => () => {
      view.inline?.stop();
      dirtyViews.delete(view);
    }, [view]);

    const setRef = useCallback(instance => {
      host.current = instance;
      if (typeof outerRef === 'function') outerRef(instance);
      else if (outerRef) outerRef.current = instance;
    }, [outerRef]);
    return <Component {...rest} ref={setRef} />;
  });
  AnimatedComponent.displayName = `Animated(${Component.displayName || Component.name || 'Component'})`;
  return AnimatedComponent;
}

const View = createAnimatedComponent(RNView);
const Text = createAnimatedComponent(RNText);
const Image = createAnimatedComponent(RNImage);
const ScrollView = createAnimatedComponent(RNScrollView);
const FlatList = createAnimatedComponent(RNFlatList);

// ---------------------------------------------------------------------------------------------
// Utilities

export const Extrapolation = {IDENTITY: 'identity', CLAMP: 'clamp', EXTEND: 'extend'};
export const Extrapolate = Extrapolation;

export function interpolate(x, input, output, type) {
  let left = Extrapolation.EXTEND, right = Extrapolation.EXTEND;
  if (typeof type === 'string') left = right = type;
  else if (type) {
    left = type.extrapolateLeft ?? type.extrapolate ?? left;
    right = type.extrapolateRight ?? type.extrapolate ?? right;
  }
  if (input.length < 2) return output[0];
  let i = 1;
  while (i < input.length - 1 && x > input[i]) i++;
  const [x0, x1, y0, y1] = [input[i - 1], input[i], output[i - 1], output[i]];
  if (x < input[0]) {
    if (left === Extrapolation.CLAMP) return output[0];
    if (left === Extrapolation.IDENTITY) return x;
  }
  if (x > input[input.length - 1]) {
    if (right === Extrapolation.CLAMP) return output[output.length - 1];
    if (right === Extrapolation.IDENTITY) return x;
  }
  if (x1 === x0) return y0;
  return y0 + ((x - x0) / (x1 - x0)) * (y1 - y0);
}

export function interpolateColor(x, input, output, colorSpace, options) {
  const colors = output.map(c => colorChannels(c) ?? [0, 0, 0, 0]);
  const channel = i => interpolate(x, input, colors.map(c => c[i]), Extrapolation.CLAMP);
  return rgba([channel(0), channel(1), channel(2), channel(3)]);
}
export const ColorSpace = {RGB: 0, HSV: 1, LAB: 2};
export const isColor = c => colorChannels(c) != null;
export function convertToRGBA(c) {
  const ch = colorChannels(c) ?? [0, 0, 0, 0];
  return [ch[0] / 255, ch[1] / 255, ch[2] / 255, ch[3]];
}
export function contrastColor(background, ...colors) {
  const lum = c => {
    const [r, g, b] = convertToRGBA(c);
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
  };
  const candidates = colors.length ? colors : ['#000000', '#ffffff'];
  const bg = lum(background);
  return candidates.reduce((best, c) => (Math.abs(lum(c) - bg) > Math.abs(lum(best) - bg) ? c : best));
}

export function clamp(value, min, max) {
  return Math.min(Math.max(value, min), max);
}

export const Easing = {
  ...RNEasing,
  bezier: (x1, y1, x2, y2) => ({factory: () => RNEasing.bezier(x1, y1, x2, y2)}),
  bezierFn: (x1, y1, x2, y2) => RNEasing.bezier(x1, y1, x2, y2),
};

export function measure(animatedRef) {
  const node = animatedRef?.current;
  let result = null;
  node?.measure?.((x, y, width, height, pageX, pageY) => {
    result = {x, y, width, height, pageX, pageY};
  });
  return result; // Fabric measures synchronously; null if the view isn't there
}
export function getRelativeCoords(animatedRef, absoluteX, absoluteY) {
  const m = measure(animatedRef);
  return m ? {x: absoluteX - m.pageX, y: absoluteY - m.pageY} : null;
}
export function scrollTo(animatedRef, x, y, animated) {
  const node = animatedRef?.current;
  if (node?.scrollToOffset) node.scrollToOffset({offset: y || x, animated});
  else node?.scrollTo?.({x, y, animated});
}
export function setNativeProps(animatedRef, props) {
  animatedRef?.current?.setNativeProps?.(props);
}
let warnedCommand = false;
export function dispatchCommand(animatedRef, commandName, args) {
  if (!warnedCommand) console.warn('react-native-reanimated on webOS: dispatchCommand is not supported');
  warnedCommand = true;
}
export function setGestureState() {}
export function getViewProp() {
  return Promise.reject(new Error('react-native-reanimated on webOS: getViewProp is not supported'));
}

export function runOnJS(fn) {
  return (...args) => queueMicrotask(() => fn(...args));
}
export function runOnUI(fn) {
  return (...args) => queueMicrotask(() => fn(...args));
}
export const executeOnUIRuntimeSync = fn => (...args) => fn(...args);
export const createWorkletRuntime = name => ({name: typeof name === 'string' ? name : name?.name});
export const runOnRuntime = (runtime, fn) => (...args) => queueMicrotask(() => fn(...args));
export const isWorkletFunction = fn => typeof fn === 'function' && fn.__workletHash != null;
export const makeShareableCloneRecursive = v => v;

const mappers = new Map();
let nextMapperId = 1;
export function startMapper(worklet, inputs) {
  const id = nextMapperId++;
  const m = new Mapper(worklet, () => {});
  m.run();
  mappers.set(id, m);
  return id;
}
export function stopMapper(id) {
  mappers.get(id)?.stop();
  mappers.delete(id);
}

// ---------------------------------------------------------------------------------------------
// Layout animations
//
// Reanimated's builders (FadeIn.duration(500), new Keyframe({...}), LinearTransition, or a custom
// function of the values) give initialValues and animations of style props, transform and the
// view's frame (originX/Y, globalOriginX/Y, width, height). They play on an AnimatedValues; the
// frame values become a translate and scale of the view where it is laid out (its content is
// scaled, where Android's would lay out again). entering: from the first render (estimated
// before layout, then measured), then the view's style again. exiting: the runtime keeps the
// removed view on screen as a ghost (GLMountingManager), animated by rnwGhost commands of its
// opacity, transform and backgroundColor. layout: when onLayout reports a new frame (it shows
// there for a frame first). Shared element transitions: see sharedMounted below.

const ZERO_FRAME = {x: 0, y: 0, width: 0, height: 0, pageX: 0, pageY: 0};

function builderOf(config) {
  if (!config) return null;
  if (typeof config.build === 'function') {
    try {
      return config.build();
    } catch (e) {
      console.warn(`react-native-reanimated on webOS: layout animation: ${e?.message ?? e}`);
      return null;
    }
  }
  return typeof config === 'function' ? config : null;
}

function layoutValues(kind, f, prev) {
  const {width: windowWidth, height: windowHeight} = Dimensions.get('window');
  const v = {windowWidth, windowHeight};
  const put = (p, g) => {
    v[`${p}OriginX`] = g.x;
    v[`${p}OriginY`] = g.y;
    v[`${p}Width`] = g.width;
    v[`${p}Height`] = g.height;
    v[`${p}GlobalOriginX`] = g.pageX;
    v[`${p}GlobalOriginY`] = g.pageY;
    v[`${p}BorderRadius`] = 0;
  };
  if (kind === 'exiting') put('current', f);
  else put('target', f);
  if (kind === 'layout') put('current', prev ?? f);
  return v;
}

// animated values -> style of a view laid out at frame f
function motionStyle(raw, f) {
  const out = {};
  let ox, oy, w, h;
  for (const [k, v] of Object.entries(raw)) {
    if (k === 'originX') ox = v;
    else if (k === 'originY') oy = v;
    else if (k === 'globalOriginX') ox = ox ?? v - f.pageX + f.x;
    else if (k === 'globalOriginY') oy = oy ?? v - f.pageY + f.y;
    else if (k === 'width') w = v;
    else if (k === 'height') h = v;
    else if (k !== 'transform') out[k] = v;
  }
  const t = [];
  if (ox != null || oy != null || w != null || h != null) {
    const W = w ?? f.width, H = h ?? f.height;
    t.push({translateX: (ox ?? f.x) + W / 2 - (f.x + f.width / 2)}, {translateY: (oy ?? f.y) + H / 2 - (f.y + f.height / 2)});
    if (f.width > 0 && w != null) t.push({scaleX: W / f.width});
    if (f.height > 0 && h != null) t.push({scaleY: H / f.height});
  }
  if (Array.isArray(raw.transform)) t.push(...raw.transform);
  if (t.length || 'transform' in raw) out.transform = t;
  return out;
}

class Motion {
  constructor(fn, kind, owner) {
    this.fn = fn;
    this.kind = kind;
    this.values = new AnimatedValues();
    if (owner) this.values.views.add(owner);
    this.frame = ZERO_FRAME;
    this.started = false;
    this.done = false;
    this.onDone = null;
    this.watch = () => {
      for (const k of this.values.keyed.values()) if (runners.has(k.sv)) return;
      this.finish(true);
    };
  }
  spec(frame, prev) {
    try {
      return this.fn(layoutValues(this.kind, frame, prev)) ?? {};
    } catch (e) {
      console.warn(`react-native-reanimated on webOS: layout animation: ${e?.message ?? e}`);
      return {};
    }
  }
  // initial values only (before layout)
  prepare(frame) {
    const spec = this.spec(frame, null);
    this.values.update(spec.initialValues ?? {}, true);
  }
  // frame: where it goes (the builder's target), prev: where it comes from, base: where the view is
  // laid out (the frame its translate and scale are from; default: frame)
  begin(frame, prev, base) {
    const spec = this.spec(frame, prev);
    this.frame = base ?? frame;
    this.callback = spec.callback;
    const initial = spec.initialValues ?? {};
    this.values.update(initial, true);
    this.values.update({...initial, ...(spec.animations ?? {})});
    this.started = true;
    frameCallbacks.add(this.watch);
    requestFrame();
  }
  current() {
    const st = motionStyle(this.values.current(), this.frame);
    return this.track ? untracked(st, this) : st;
  }
  finish(finished) {
    if (this.done) return;
    this.done = true;
    frameCallbacks.delete(this.watch);
    if (!finished) this.values.keyed.forEach(k => cancelAnimation(k.sv));
    this.onDone?.(finished);
    if (this.started) this.callback?.(finished);
  }
  stop() {
    this.finish(false);
  }
}

const activeMotions = view => [view.entering, view.layout, view.shared].filter(m => m && !m.done);

// the shadow node of a host component's public instance (React Native's getNodeFromPublicInstance)
function nodeOf(instance) {
  const i = instance?.getNativeScrollRef?.() ?? instance;
  const handle = i?.__internalInstanceHandle ?? i?._internalInstanceHandle;
  return handle?.stateNode?.node ?? null;
}
function command(node, name, args = []) {
  if (node) global.nativeFabricUIManager?.dispatchCommand(node, name, args);
}
// where the view is laid out, its transform left out (measure() includes it: a view measured
// mid-animation would report where the animation shows it). Page coordinates: origins too.
function measureNode(instance) {
  const r = global.nativeFabricUIManager?.getBoundingClientRect?.(nodeOf(instance), false);
  if (Array.isArray(r)) return {x: r[0], y: r[1], width: r[2], height: r[3], pageX: r[0], pageY: r[1]};
  let f = null;
  instance?.measure?.((x, y, width, height, pageX, pageY) => {
    f = {x: pageX, y: pageY, width, height, pageX, pageY};
  });
  return f;
}

// an entering motion from the first render: at its initial values, estimated before layout
function makeMotion(config, kind, view) {
  const fn = builderOf(config);
  if (!fn) return null;
  const m = new Motion(fn, kind, view);
  m.prepare(ZERO_FRAME);
  m.onDone = () => restoreStyle(view, m);
  return m;
}

// after an entering or layout motion: its props back to the view's style
const STYLE_DEFAULTS = {opacity: 1, transform: []};
function restoreStyle(view, m) {
  const node = view.host?.current;
  if (!node?.setNativeProps) return;
  const base = StyleSheet.flatten(view.baseStyle) ?? {};
  const reset = {};
  for (const k of Object.keys(m.current())) reset[k] = base[k] ?? STYLE_DEFAULTS[k] ?? null;
  node.setNativeProps({style: reset});
  view.markDirty(); // other animated styles over it again
}

function layoutChanged(view, instance) {
  const f = measureNode(instance);
  const prev = view.frame;
  view.frame = f;
  if (!f || !prev || !view.props.layout) return;
  if (f.x === prev.x && f.y === prev.y && f.width === prev.width && f.height === prev.height) return;
  // from where it shows now (a transition under way included)
  const from = view.layout && !view.layout.done ? shownFrame(view.layout, prev) : prev;
  view.layout?.stop();
  const fn = builderOf(view.props.layout);
  if (!fn) return;
  const m = new Motion(fn, 'layout', view);
  m.onDone = () => restoreStyle(view, m);
  view.layout = m;
  m.begin(f, from);
  view.markDirty();
}
function shownFrame(m, f) {
  const r = m.values.current();
  return {...f, x: r.originX ?? f.x, y: r.originY ?? f.y, width: r.width ?? f.width, height: r.height ?? f.height};
}

// ---------------------------------------------------------------------------------------------
// Shared element transitions (sharedTransitionTag) between native-stack screens. A view that
// mounts with the tag of a view on another screen (a push) flies from where that one is to its
// own place; when a pop takes its screen (StackScreenContext.leaving) it flies back to the one
// on the screen under it, and the stack keeps the leaving screen until it lands
// (sharedFlights). Its counterpart is hidden meanwhile. The flight is a layout motion
// (sharedTransitionStyle, a SharedTransition: by default the frame, 500 ms) whose path is
// across the screen: the movement of its screen (the stack's slide) is taken out every frame.

const sharedViews = new Map(); // tag -> views with it, in mount order

function sharedPeer(view) {
  let peer = null;
  for (const v of sharedViews.get(view.props.sharedTransitionTag) ?? [])
    if (v !== view && v.host.current && !v.screen?.leaving && v.screen?.key !== view.screen?.key) peer = v;
  return peer;
}
function sharedMounted(view) {
  const tag = view.props.sharedTransitionTag;
  view.sharedTag = tag;
  if (!sharedViews.has(tag)) sharedViews.set(tag, new Set());
  const peer = view.screen && !view.screen.leaving ? sharedPeer(view) : null;
  sharedViews.get(tag).add(view);
  if (!peer) return;
  const to = measureNode(view.host.current), from = measureNode(peer.host.current);
  if (to && from) fly(view, to, from, to, peer, true);
}
function sharedLeaving(view) {
  const peer = sharedPeer(view);
  if (!peer) return;
  const base = measureNode(view.host.current), to = measureNode(peer.host.current);
  if (base && to) fly(view, base, base, to, peer, false);
}
function sharedUnmounted(view) {
  view.shared?.stop();
  const set = sharedViews.get(view.sharedTag);
  if (!set) return;
  set.delete(view);
  if (!set.size) sharedViews.delete(view.sharedTag);
}

// view (laid out at base) flies from `from` to `to`; peer hidden until it lands. restore: give the
// view its style back after (not when it leaves with its screen: it would show where it was)
function fly(view, base, from, to, peer, restore) {
  const fn = builderOf(view.props.sharedTransitionStyle ?? view.props.sharedTransition ?? SharedTransition);
  if (!fn) return;
  view.shared?.stop();
  const m = new Motion(fn, 'layout', view);
  m.track = view.host;
  const hidden = peer.host.current;
  hidden?.setNativeProps?.({style: {opacity: 0}});
  sharedFlights.start();
  m.onDone = () => {
    if (restore) restoreStyle(view, m);
    if (peer.host.current === hidden && hidden?.setNativeProps) {
      hidden.setNativeProps({style: {opacity: StyleSheet.flatten(peer.baseStyle)?.opacity ?? 1}});
      peer.markDirty();
    }
    sharedFlights.end();
  };
  view.shared = m;
  m.begin(to, from, base);
  view.markDirty();
}

// a motion's style with its view's ancestors' movement taken out: where the view shows (its
// rect with transforms) less where it is laid out and the translate given it last frame is how
// far the screen it is on has moved
function untracked(st, m) {
  const node = nodeOf(m.track.current);
  const um = global.nativeFabricUIManager;
  const shown = node && um?.getBoundingClientRect?.(node, true), laid = node && um?.getBoundingClientRect?.(node, false);
  const t = st.transform ?? [];
  let mx = 0, my = 0;
  for (const e of t) { mx += e?.translateX ?? 0; my += e?.translateY ?? 0; }
  let ax = 0, ay = 0;
  if (Array.isArray(shown) && Array.isArray(laid) && m.shift) {
    ax = shown[0] + shown[2] / 2 - (laid[0] + laid[2] / 2) - m.shift.x;
    ay = shown[1] + shown[3] / 2 - (laid[1] + laid[3] / 2) - m.shift.y;
  }
  m.shift = {x: mx - ax, y: my - ay};
  return {...st, transform: [{translateX: -ax}, {translateY: -ay}, ...t]};
}

// SharedTransition (sharedTransitionStyle): the frame from the counterpart's to the view's own,
// withTiming over duration (500 ms), or custom(values => animations) with Reanimated's values
// (currentOriginX/Y, currentWidth/Height, targetOriginX/Y, targetWidth/Height, ...). Other
// methods (progressAnimation, defaultTransitionType, reduceMotion, springify) are accepted.
function sharedTransition(state) {
  const api = {
    duration: ms => sharedTransition({...state, duration: ms}),
    custom: fn => sharedTransition({...state, custom: fn}),
    getDuration: () => state.duration,
    build: () => values => {
      const initialValues = {originX: values.currentOriginX, originY: values.currentOriginY,
        width: values.currentWidth, height: values.currentHeight};
      const timing = v => withTiming(v, {duration: state.duration});
      const animations = state.custom ? (state.custom(values) ?? {}) : {originX: timing(values.targetOriginX),
        originY: timing(values.targetOriginY), width: timing(values.targetWidth), height: timing(values.targetHeight)};
      return {initialValues, animations};
    },
  };
  const proxy = new Proxy(function () {}, {
    get(t, prop) {
      if (prop in api) return api[prop];
      if (prop === 'name' || prop === 'displayName') return 'SharedTransition';
      if (prop === 'createInstance') return () => proxy;
      if (typeof prop === 'symbol' || prop === 'then' || prop === 'prototype') return t[prop];
      return () => proxy;
    },
    construct: () => proxy,
    apply: () => proxy,
  });
  return proxy;
}
export const SharedTransition = sharedTransition({duration: 500, custom: null});

// exiting: the removed view's ghost, animated by commands (the node outlives the view)
function playExiting(config, instance) {
  const node = nodeOf(instance);
  if (!node) return;
  const f = measureNode(instance);
  const fn = builderOf(config);
  if (!fn || !f) {
    command(node, 'rnwGhostDone');
    return;
  }
  const m = new Motion(fn, 'exiting', null);
  const ghost = {
    markDirty() {
      dirtyViews.add(ghost);
      requestFrame();
    },
    apply() {
      const st = m.current();
      const props = {};
      if (st.opacity != null) props.opacity = st.opacity;
      if (st.transform) props.transform = st.transform;
      if (st.backgroundColor != null) props.backgroundColor = processColor(st.backgroundColor);
      command(node, 'rnwGhost', [props]);
    },
  };
  m.values.views.add(ghost);
  m.onDone = () => {
    ghost.apply();
    command(node, 'rnwGhostDone');
  };
  m.begin(f, null);
  ghost.apply();
}

export {BaseAnimationBuilder, ComplexAnimationBuilder, Keyframe} from 'react-native-reanimated/lib/module/layoutReanimation/animationBuilder/index.js';
export * from 'react-native-reanimated/lib/module/layoutReanimation/defaultAnimations/index.js';
export * from 'react-native-reanimated/lib/module/layoutReanimation/defaultTransitions/index.js';



export const LayoutAnimationConfig = ({children}) => children ?? null;
export const SharedTransitionBoundary = ({children}) => children ?? null;
export const ReducedMotionConfig = () => null;
export const PerformanceMonitor = () => null;
export const enableLayoutAnimations = () => {};
export const configureReanimatedLogger = () => {};
export const ReanimatedLogLevel = {warn: 1, error: 2};
export const ReduceMotion = {System: 'system', Always: 'always', Never: 'never'};
export const SensorType = {ACCELEROMETER: 1, GYROSCOPE: 2, GRAVITY: 3, MAGNETIC_FIELD: 4, ROTATION: 5};
export const IOSReferenceFrame = {XArbitraryZVertical: 0, XArbitraryCorrectedZVertical: 1, XMagneticNorthZVertical: 2, XTrueNorthZVertical: 3, Auto: 4};
export const InterfaceOrientation = {ROTATION_0: 0, ROTATION_90: 90, ROTATION_180: 180, ROTATION_270: 270};
export const KeyboardState = {UNKNOWN: 0, OPENING: 1, OPEN: 2, CLOSING: 3, CLOSED: 4};
export const SharedTransitionType = {ANIMATION: 'animation', PROGRESS_ANIMATION: 'progressAnimation'};
export const ScreenTransition = {};
export const startScreenTransition = () => {};
export const finishScreenTransition = () => {};
export class NativeEventsManager {
  attachEvents() {}
  detachEvents() {}
  updateEvents() {}
}
export const createAnimatedPropAdapter = adapter => adapter;
export const getUseOfValueInStyleWarning = () => '';
export const isConfigured = () => true;
export const isReanimated3 = () => false;
export const reanimatedVersion = '4.8.0';
export const getStaticFeatureFlag = () => false;
export const getDynamicFeatureFlag = () => false;
export const setDynamicFeatureFlag = () => {};
export const addWhitelistedNativeProps = () => {};
export const addWhitelistedUIProps = () => {};
export const setUpTests = () => {};
export const withReanimatedTimer = fn => fn();
export const advanceAnimationByTime = () => {};
export const advanceAnimationByFrame = () => {};
export const getAnimatedStyle = () => ({});
export const DynamicColorIOS = c => c?.light ?? c;
export {PlatformColor, processColor};

export const GentleSpringConfig = {damping: 120, mass: 4, stiffness: 900};
export const GentleSpringConfigWithDuration = {duration: 550, dampingRatio: 1};
export const SnappySpringConfig = {damping: 110, mass: 4, stiffness: 900, overshootClamping: true};
export const SnappySpringConfigWithDuration = {duration: 550, dampingRatio: 0.92, overshootClamping: true};
export const WigglySpringConfig = {damping: 90, mass: 4, stiffness: 900};
export const WigglySpringConfigWithDuration = {duration: 550, dampingRatio: 0.75};
export const Reanimated3DefaultSpringConfig = {damping: 10, mass: 1, stiffness: 100};
export const Reanimated3DefaultSpringConfigWithDuration = {duration: 1333, dampingRatio: 0.5};

const Animated = {View, Text, Image, ScrollView, FlatList, createAnimatedComponent, addWhitelistedNativeProps, addWhitelistedUIProps};
export default Animated;
