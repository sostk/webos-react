// React DevTools hook settings, kept for the lifetime of the JS runtime.
let settings = null;
export function setGlobalHookSettings(value) {
  settings = value;
}
export function getGlobalHookSettings() {
  return settings;
}
