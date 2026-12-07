// The TV's media players (NDL slots) shared by Video.js and compat/expo-modules/ExpoAudio.js: five
// from webOS 5, one before. NDL refuses to unload media that is still loading, though loading other
// media in the slot replaces it. So a slot left while loading is free for the next player at once,
// and if none takes it, its media is unloaded when it has loaded (it would stay loaded otherwise).
import {DeviceEventEmitter, TurboModuleRegistry} from 'react-native';

const Media = TurboModuleRegistry.get('WebOSMediaPlayer');
const dropped = new Map(); // slot left while loading -> {windowId, stop}

/** A player for `windowId` ('' for sound alone), or -1 if the TV has none free. */
export function acquireSlot(windowId) {
  const take = ([slot, {stop}]) => {
    stop();
    Media.release(slot);
    return Media.create(windowId);
  };
  const same = [...dropped].find(([, d]) => d.windowId === windowId);
  if (same) return take(same);
  const slot = Media.create(windowId);
  return slot < 0 && dropped.size ? take([...dropped][0]) : slot;
}

/** Unloads and frees a slot. `settled`: its media has loaded or failed. */
export function releaseSlot(slot, windowId, settled) {
  if (Media.unload(slot) || settled) return Media.release(slot);
  const stop = () => {
    clearTimeout(timer);
    sub.remove();
    dropped.delete(slot);
  };
  const free = () => {
    stop();
    Media.unload(slot);
    Media.release(slot);
  };
  const timer = setTimeout(free, 180000); // it may never answer
  const sub = DeviceEventEmitter.addListener('webosMediaEvent', ({slot: s, event}) => {
    if (s === slot && event && (event.loadCompleted || event.error || event.unloadCompleted)) free();
  });
  dropped.set(slot, {windowId, stop});
}
