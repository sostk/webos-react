// LEFT / RIGHT on a focused control (compat/picker.js, compat/slider.js): const {focused, onFocus,
// onBlur} = useLeftRight(dir => ...), dir -1 or 1, on each press and repeat.
import {useRef, useState} from 'react';
import {useTVEventHandler} from '../tvEvents';

export function useLeftRight(onMove) {
  const [focused, setFocused] = useState(false);
  const focusedAt = useRef(null); // null: not focused
  useTVEventHandler(evt => {
    if (focusedAt.current == null || evt.eventKeyAction === 1) return;
    // a key's focus change comes just before its event: the arrow that moved focus here isn't a step
    if (Date.now() - focusedAt.current < 60) return;
    if (evt.eventType === 'right') onMove(1);
    else if (evt.eventType === 'left') onMove(-1);
  });
  return {
    focused,
    onFocus: () => { focusedAt.current = Date.now(); setFocused(true); },
    onBlur: () => { focusedAt.current = null; setFocused(false); },
  };
}
