// Switch on webOS: a track and a thumb drawn with views, focusable with the remote (OK toggles,
// a ring shows focus), no native switch view. Same props as on the other platforms: value,
// onValueChange(value), onChange({nativeEvent: {value}}), disabled, trackColor {false, true},
// thumbColor, ios_backgroundColor (the off track when trackColor.false is not given).
import * as React from 'react';
import Animated from '../../Animated/Animated';
import StyleSheet from '../../StyleSheet/StyleSheet';
import Pressable from '../Pressable/Pressable';

const TRACK_W = 64;
const TRACK_H = 34;
const THUMB = 26;
const PAD = (TRACK_H - THUMB) / 2;

const Switch = React.forwardRef(function Switch(props, ref) {
  const {
    value = false, onValueChange, onChange, disabled = false, trackColor, thumbColor, ios_backgroundColor,
    style, onFocus, onBlur, ...rest
  } = props;
  const [focused, setFocused] = React.useState(false);
  const position = React.useRef(new Animated.Value(value ? 1 : 0)).current;
  React.useEffect(() => {
    Animated.timing(position, {toValue: value ? 1 : 0, duration: 150, useNativeDriver: true}).start();
  }, [value, position]);
  const offColor = trackColor?.false ?? ios_backgroundColor ?? 'rgba(255,255,255,0.28)';
  const onColor = trackColor?.true ?? '#4fc3f7';
  const translateX = position.interpolate({inputRange: [0, 1], outputRange: [0, TRACK_W - THUMB - 2 * PAD]});
  return (
    <Pressable
      ref={ref}
      disabled={disabled}
      focusable={!disabled}
      accessibilityRole="switch"
      accessibilityState={{checked: value, disabled}}
      onFocus={e => { setFocused(true); onFocus?.(e); }}
      onBlur={e => { setFocused(false); onBlur?.(e); }}
      onPress={() => {
        const next = !value;
        onChange?.({nativeEvent: {value: next}});
        onValueChange?.(next);
      }}
      style={[
        styles.track,
        {backgroundColor: value ? onColor : offColor, opacity: disabled ? 0.45 : 1},
        focused && styles.focused,
        style,
      ]}
      {...rest}>
      <Animated.View style={[styles.thumb, {backgroundColor: thumbColor ?? '#ffffff', transform: [{translateX}]}]} />
    </Pressable>
  );
});

Switch.displayName = 'Switch';

const styles = StyleSheet.create({
  track: {width: TRACK_W, height: TRACK_H, borderRadius: TRACK_H / 2, padding: PAD, justifyContent: 'center'},
  focused: {borderWidth: 3, borderColor: '#ffffff', padding: PAD - 3},
  thumb: {width: THUMB, height: THUMB, borderRadius: THUMB / 2},
});

export default Switch;
