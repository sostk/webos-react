// Pressable for webOS: React Native's, with the TV's focus in its state, as on react-native-tvos:
//
//   <Pressable style={({pressed, focused}) => [styles.card, focused && styles.focused]}>
//     {({focused}) => <Text style={focused && styles.focusedText}>Movies</Text>}
//   </Pressable>
//
// `focused` follows the view's onFocus / onBlur (D-pad or Magic Remote). onFocus and onBlur props
// are still called. Without a style or children function there is no extra state or re-render.
import * as React from 'react';
import {memo, useCallback, useState} from 'react';
import Pressable from './Pressable'; // react-native's (see metro.js)

function WebOSPressable({style, children, onFocus, onBlur, ...props}, ref) {
  const tracks = typeof style === 'function' || typeof children === 'function';
  const [focused, setFocused] = useState(false);
  const handleFocus = useCallback(e => {
    tracks && setFocused(true);
    onFocus?.(e);
  }, [tracks, onFocus]);
  const handleBlur = useCallback(e => {
    tracks && setFocused(false);
    onBlur?.(e);
  }, [tracks, onBlur]);
  return (
    <Pressable
      {...props}
      ref={ref}
      onFocus={handleFocus}
      onBlur={handleBlur}
      style={typeof style === 'function' ? state => style({...state, focused}) : style}
      children={typeof children === 'function' ? state => children({...state, focused}) : children}
    />
  );
}

const MemoedPressable = memo(React.forwardRef(WebOSPressable));
MemoedPressable.displayName = 'Pressable';
export default MemoedPressable;
