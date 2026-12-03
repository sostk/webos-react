// react-native-worklets on webOS, without its native runtime: worklets run on the JS thread
// (see react-native-reanimated.js, which uses no worklet runtime either).
'use strict';

const later = fn => (...args) => queueMicrotask(() => fn(...args));

export const runOnJS = later;
export const runOnUI = later;
export const runOnUIAsync = fn => (...args) => Promise.resolve().then(() => fn(...args));
export const runOnUISync = fn => (...args) => fn(...args);
export const executeOnUIRuntimeSync = runOnUISync;
export const scheduleOnRN = (fn, ...args) => queueMicrotask(() => fn(...args));
export const scheduleOnUI = scheduleOnRN;
export const createWorkletRuntime = name => ({name: typeof name === 'string' ? name : name?.name});
export const runOnRuntime = (runtime, fn) => later(fn);
export const scheduleOnRuntime = (runtime, fn, ...args) => queueMicrotask(() => fn(...args));
export const isWorkletFunction = fn => typeof fn === 'function' && fn.__workletHash != null;
export const makeShareable = v => v;
export const makeShareableCloneRecursive = v => v;
export const createSerializable = v => v;
export const isShareableRef = () => false;
export const isSerializableRef = () => false;
export const createSynchronizable = initial => {
  let value = initial;
  return {
    getDirty: () => value,
    getBlocking: () => value,
    setBlocking: v => { value = typeof v === 'function' ? v(value) : v; },
    lock() {},
    unlock() {},
  };
};
export const RuntimeKind = {ReactNative: 1, UI: 2, Worker: 3};
export const getRuntimeKind = () => RuntimeKind.ReactNative;
export const WorkletsModule = {};
