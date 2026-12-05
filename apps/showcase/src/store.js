// What the app remembers between launches, in MMKV: My List and playback positions.
import {createMMKV} from 'react-native-mmkv';
import {useCallback, useSyncExternalStore} from 'react';

const storage = createMMKV({id: 'showcase'});
const listeners = new Set();
const emit = () => listeners.forEach(l => l());
const subscribe = l => { listeners.add(l); return () => listeners.delete(l); };

const readJSON = (key, fallback) => {
  try { const s = storage.getString(key); return s ? JSON.parse(s) : fallback; } catch { return fallback; }
};
let myList = readJSON('myList', []);
let progress = readJSON('progress', {}); // id -> {position, duration, at}

export function useMyList() {
  const list = useSyncExternalStore(subscribe, () => myList);
  const toggle = useCallback(id => {
    myList = myList.includes(id) ? myList.filter(x => x !== id) : [id, ...myList];
    storage.set('myList', JSON.stringify(myList));
    emit();
  }, []);
  return [list, toggle];
}

export function useProgress() {
  return useSyncExternalStore(subscribe, () => progress);
}

export function saveProgress(id, position, duration) {
  const done = duration > 0 && position > duration - 15; // watched to the end: no longer "continue"
  const next = {...progress};
  if (done || position < 5) delete next[id];
  else next[id] = {position, duration, at: Date.now()};
  progress = next;
  storage.set('progress', JSON.stringify(progress));
  emit();
}

export const launches = (() => {
  const n = (storage.getNumber('launches') ?? 0) + 1;
  storage.set('launches', n);
  return n;
})();
