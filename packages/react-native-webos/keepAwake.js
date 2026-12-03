// Keeping the TV's screen on. webOS starts its screensaver after a while without input (130 s on a
// C1); a TV app allows it, so a still screen doesn't burn into an OLED panel, and holds it off only
// while something moves that the viewer watches: a playing <Video> does so itself.
// The same names as expo-keep-awake:
//
//   useKeepAwake();                       // while the component is mounted
//   activateKeepAwake('slideshow');        // until deactivateKeepAwake('slideshow')
//
// How: the screensaver is a no-input timer in com.webos.service.nop ("[TIMER]ScreenSaver:<s>");
// while a request is active it is reset every 30 s, as LG's SDL does when an app blocks the
// screensaver at startup.
import {useEffect} from 'react';
import {Luna} from './luna';

const active = new Set();
let timer = null;
let timerId = null; // "[TIMER]ScreenSaver:130"

async function screenSaverTimerId() {
  if (timerId) return timerId;
  let seconds = 130;
  try {
    const r = await Luna.call('luna://com.webos.service.config/getConfigs',
      {configNames: ['com.webos.service.nop.screenSaverTimeout']});
    seconds = Number(r.configs?.['com.webos.service.nop.screenSaverTimeout']) || seconds;
  } catch {}
  timerId = `[TIMER]ScreenSaver:${seconds}`;
  return timerId;
}

async function reset() {
  try {
    await Luna.call('luna://com.webos.service.nop/removeNopTimer', {timerId: await screenSaverTimerId(), option: 'reset'});
  } catch (e) {
    console.warn(`keepAwake: the screensaver timer could not be reset: ${e.message}`);
  }
}

function update() {
  if (active.size > 0 && !timer) {
    reset();
    timer = setInterval(reset, 30000);
  } else if (active.size === 0 && timer) {
    clearInterval(timer);
    timer = null;
  }
}

export function activateKeepAwake(tag = 'ExpoKeepAwakeDefaultTag') {
  active.add(tag);
  update();
}

export function deactivateKeepAwake(tag = 'ExpoKeepAwakeDefaultTag') {
  active.delete(tag);
  update();
}

let nextTag = 0;
export function useKeepAwake(tag, options) {
  useEffect(() => {
    if (options?.isEnabled === false) return undefined;
    const t = tag ?? `useKeepAwake-${++nextTag}`;
    activateKeepAwake(t);
    return () => deactivateKeepAwake(t);
  }, [tag, options?.isEnabled]);
}
