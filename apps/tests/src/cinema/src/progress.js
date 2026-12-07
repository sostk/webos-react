// Where each title was left: {[id]: {position, duration, at}} in AsyncStorage (DB8 on webOS).
import AsyncStorage from '@react-native-async-storage/async-storage';
import {useEffect, useState} from 'react';

const KEY = 'progress:v1';
let cache = null;
const listeners = new Set();

async function load() {
  if (cache) return cache;
  try {
    cache = JSON.parse((await AsyncStorage.getItem(KEY)) ?? '{}') ?? {};
  } catch {
    cache = {};
  }
  return cache;
}

function publish() {
  for (const l of listeners) l({...cache});
  AsyncStorage.setItem(KEY, JSON.stringify(cache)).catch(() => {});
}

export async function getProgress(id) {
  return (await load())[id] ?? null;
}

// Saved only once it is worth resuming; cleared near the end (watched).
export async function saveProgress(id, position, duration) {
  await load();
  if (!duration || !isFinite(duration)) return;
  if (position < 10 || position > duration - 15) delete cache[id];
  else cache[id] = {position, duration, at: Date.now()};
  publish();
}

export function useProgress() {
  const [all, setAll] = useState(cache ?? {});
  useEffect(() => {
    listeners.add(setAll);
    load().then(c => setAll({...c}));
    return () => listeners.delete(setAll);
  }, []);
  return all;
}
