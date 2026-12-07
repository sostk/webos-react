// @react-native-picker/picker for webOS: the selected item's label in a focusable box; OK and RIGHT
// move to the next item, LEFT to the previous one (onValueChange(value, index)). Focus leaves it up
// or down.
import React, {forwardRef} from 'react';
import {Pressable, StyleSheet, Text} from 'react-native';
import TVFocusGuideView from '../TVFocusGuideView';
import {useLeftRight} from './remoteKeys';

function items(children) {
  const out = [];
  React.Children.forEach(children, c => {
    if (!React.isValidElement(c)) return;
    if (c.type === React.Fragment) out.push(...items(c.props.children));
    else out.push(c.props);
  });
  return out;
}

export const Picker = forwardRef(function Picker(props, ref) {
  const {selectedValue, onValueChange, enabled = true, children, style, itemStyle, numberOfLines = 1, testID,
    accessibilityLabel, onFocus, onBlur} = props;
  const list = items(children);
  const index = Math.max(0, list.findIndex(i => i.value === selectedValue));
  const go = d => {
    if (!enabled) return;
    // the next item that can be chosen, round the ends
    for (let k = 1; k < list.length; k++) {
      const i = (index + d * k + list.length * k) % list.length;
      if (list[i].enabled !== false) return onValueChange?.(list[i].value, i);
    }
  };
  const keys = useLeftRight(go);
  const cur = list[index];
  // only the text's colour and font go to the label (a View ignores them)
  const {color, fontSize, fontFamily, fontWeight} = StyleSheet.flatten(style) ?? {};
  return (
    <TVFocusGuideView trapFocusLeft trapFocusRight style={[styles.box, style, keys.focused && styles.focused, !enabled && styles.disabled]}>
      <Pressable ref={ref} testID={testID} disabled={!enabled} focusable={enabled} onPress={() => go(1)} accessibilityRole="combobox"
        accessibilityLabel={accessibilityLabel ?? (cur ? String(cur.label ?? cur.value) : undefined)}
        onFocus={e => { keys.onFocus(); onFocus?.(e); }} onBlur={e => { keys.onBlur(); onBlur?.(e); }}
        style={styles.press}>
        <Text numberOfLines={numberOfLines}
          style={[styles.text, defined({color, fontSize, fontFamily, fontWeight}), itemStyle, cur?.style, cur?.color != null && {color: cur.color}]}>
          {cur ? `‹  ${cur.label ?? String(cur.value)}  ›` : ''}
        </Text>
      </Pressable>
    </TVFocusGuideView>
  );
});
const defined = o => Object.fromEntries(Object.entries(o).filter(([, v]) => v !== undefined));
Picker.Item = function PickerItem() { return null; };
Picker.MODE_DIALOG = 'dialog';
Picker.MODE_DROPDOWN = 'dropdown';
export const PickerIOS = Picker;
export default Picker;

const styles = StyleSheet.create({
  box: {minHeight: 48, borderRadius: 8, backgroundColor: 'rgba(127,127,127,0.2)'},
  focused: {backgroundColor: 'rgba(255,255,255,0.25)'},
  disabled: {opacity: 0.4},
  press: {flexGrow: 1, justifyContent: 'center', paddingHorizontal: 16},
  text: {fontSize: 24, color: '#e8eef5'},
});
