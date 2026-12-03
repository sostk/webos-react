// react-native-gesture-handler/ReanimatedSwipeable for webOS. A TV can't swipe: the row's actions
// are shown by the ref's openLeft() / openRight() (say, from a long press or a menu key), beside
// the row, and hidden by close() / reset().
import React, {forwardRef, useImperativeHandle, useMemo, useState} from 'react';
import {View} from 'react-native';

export const SwipeDirection = {LEFT: 'left', RIGHT: 'right'};

const Swipeable = forwardRef(function Swipeable(
  {children, renderLeftActions, renderRightActions, onSwipeableOpen, onSwipeableClose, onSwipeableWillOpen,
    onSwipeableWillClose, containerStyle, childrenContainerStyle, testID}, ref) {
  const [open, setOpen] = useState(null); // 'left' | 'right' | null
  const methods = useMemo(() => {
    const show = side => {
      const direction = side === 'left' ? SwipeDirection.RIGHT : SwipeDirection.LEFT; // the library's: the swipe's direction
      onSwipeableWillOpen?.(direction);
      setOpen(side);
      onSwipeableOpen?.(direction);
    };
    const hide = () => setOpen(prev => {
      if (prev) {
        const direction = prev === 'left' ? SwipeDirection.RIGHT : SwipeDirection.LEFT;
        onSwipeableWillClose?.(direction);
        onSwipeableClose?.(direction);
      }
      return null;
    });
    return {openLeft: () => show('left'), openRight: () => show('right'), close: hide, reset: () => setOpen(null)};
  }, [onSwipeableOpen, onSwipeableClose, onSwipeableWillOpen, onSwipeableWillClose]);
  useImperativeHandle(ref, () => methods, [methods]);
  // the library passes shared values: progress (0..1) and translation
  const progress = {value: open ? 1 : 0};
  const translation = {value: 0};
  return (
    <View testID={testID} style={[{flexDirection: 'row', overflow: 'hidden'}, containerStyle]}>
      {open === 'left' && renderLeftActions ? <View style={{flexDirection: 'row'}}>{renderLeftActions(progress, translation, methods)}</View> : null}
      <View style={[{flex: 1}, childrenContainerStyle]}>{children}</View>
      {open === 'right' && renderRightActions ? <View style={{flexDirection: 'row'}}>{renderRightActions(progress, translation, methods)}</View> : null}
    </View>
  );
});

export default Swipeable;
