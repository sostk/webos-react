// @react-native-community/slider for webOS: a track and thumb the remote moves. Focus it (it takes
// focus like a button), then LEFT / RIGHT step the value (step, else a hundredth of the range;
// held keys repeat): onSlidingStart on the first step, onValueChange each, onSlidingComplete once
// the keys rest (0.6 s). Focus leaves it up or down. As in the library, the slider keeps the value
// it was moved to until the `value` prop changes; ref.updateValue(v) sets it. The thumb is always
// the plain one (no thumbImage, StepMarker, vertical).
import React, {forwardRef, useEffect, useImperativeHandle, useRef, useState} from 'react';
import {Pressable, StyleSheet, View} from 'react-native';
import TVFocusGuideView from '../TVFocusGuideView';
import {useLeftRight} from './remoteKeys';

const Slider = forwardRef(function Slider(props, ref) {
  const {value, minimumValue = 0, maximumValue = 1, step = 0, disabled = false, lowerLimit, upperLimit,
    minimumTrackTintColor = '#fff', maximumTrackTintColor = 'rgba(255,255,255,0.3)',
    thumbTintColor = '#fff', style, inverted = false, testID, accessibilityLabel, onFocus, onBlur} = props;
  const initial = value ?? minimumValue;
  const [shown, setShown] = useState(initial);
  const current = useRef(initial); // what `shown` will be: key repeats can outrun renders
  const timer = useRef(null); // set while sliding
  const latest = useRef(props);
  latest.current = props;
  const set = v => {
    current.current = v;
    setShown(v);
  };
  useEffect(() => {
    if (value != null && !timer.current) set(value);
  }, [value]);
  useEffect(() => () => clearTimeout(timer.current), []);
  useImperativeHandle(ref, () => ({updateValue: set}), []);

  const range = maximumValue - minimumValue || 1;
  const clamp = v => {
    const x = step > 0 ? minimumValue + Math.round((v - minimumValue) / step) * step : v;
    return Math.max(minimumValue, lowerLimit ?? minimumValue, Math.min(maximumValue, upperLimit ?? maximumValue, x));
  };
  const keys = useLeftRight(dir => {
    if (disabled) return;
    const from = current.current;
    const x = clamp(from + (inverted ? -dir : dir) * (step > 0 ? step : range / 100));
    if (x === from && !timer.current) return; // at an end
    if (!timer.current) props.onSlidingStart?.(from);
    clearTimeout(timer.current);
    timer.current = setTimeout(() => {
      timer.current = null;
      latest.current.onSlidingComplete?.(current.current);
    }, 600);
    if (x === from) return;
    set(x);
    props.onValueChange?.(x);
  });
  const p = Math.max(0, Math.min(1, (shown - minimumValue) / range));
  const at = inverted ? 1 - p : p;
  return (
    <TVFocusGuideView trapFocusLeft trapFocusRight style={[styles.box, style]}>
      <Pressable testID={testID} disabled={disabled} focusable={!disabled} accessibilityRole="adjustable" accessibilityLabel={accessibilityLabel}
        accessibilityValue={{min: minimumValue, max: maximumValue, now: shown}}
        onFocus={e => { keys.onFocus(); onFocus?.(e); }} onBlur={e => { keys.onBlur(); onBlur?.(e); }}
        style={styles.fill}>
        <View style={[styles.track, {backgroundColor: maximumTrackTintColor}]}>
          <View style={[styles.track, {position: 'absolute', left: inverted ? undefined : 0, right: inverted ? 0 : undefined, width: `${p * 100}%`, backgroundColor: minimumTrackTintColor}]} />
        </View>
        <View pointerEvents="none" style={[styles.thumb, {left: `${at * 100}%`, backgroundColor: thumbTintColor},
          keys.focused && styles.thumbFocused, disabled && {opacity: 0.4}]} />
      </Pressable>
    </TVFocusGuideView>
  );
});

const styles = StyleSheet.create({
  box: {minHeight: 40},
  fill: {flexGrow: 1, justifyContent: 'center'},
  track: {height: 4, borderRadius: 2, overflow: 'hidden'},
  thumb: {position: 'absolute', width: 16, height: 16, marginLeft: -8, borderRadius: 8, top: '50%', marginTop: -8},
  thumbFocused: {width: 24, height: 24, marginLeft: -12, marginTop: -12, borderRadius: 12, borderWidth: 3, borderColor: 'rgba(255,255,255,0.6)'},
});

export default Slider;
