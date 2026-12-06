// expo-router's NativeTabs on webOS (expo-router/build/native-tabs/NativeTabsView.js, which only
// throws off iOS, Android and the web): a TV tab bar, a row of tabs at the top that the D-pad
// moves along (OK selects one, as a tap does), over the selected tab's screen. A screen stays
// mounted once visited, as with the native tab bars. Colours and label styles are NativeTabs'
// own (backgroundColor, indicatorColor, labelStyle, iconColor, tintColor, badges).
// Swapped in by react-native-webos/metro.
import React, {useState} from 'react';
import {Image, Pressable, StyleSheet, Text, View} from 'react-native';
import {
  ScreenContent,
  useSelectedScreenKey,
  useSharedScreenProps,
} from 'expo-router/build/native-tabs/NativeTabsView.shared';

export function NativeTabsView(props) {
  const {tabs, hidden, onTabChange} = props;
  const {selectedScreenKey, provenance} = useSelectedScreenKey(props);
  const [visited, setVisited] = useState(() => new Set());
  if (!visited.has(selectedScreenKey)) setVisited(new Set(visited).add(selectedScreenKey));
  if (tabs.length === 0) return null;
  const first = tabs[0].options ?? {};
  const select = name => {
    if (name !== selectedScreenKey) onTabChange({selectedKey: name, provenance, isNativeAction: true});
  };
  return (
    <View style={styles.root}>
      {!hidden && (
        <View style={[styles.bar, {backgroundColor: first.backgroundColor ?? '#101418'}]} accessibilityRole="tablist">
          {tabs.map(tab => (
            <Tab key={tab.name} name={tab.name} options={tab.options ?? {}} isFocused={tab.name === selectedScreenKey}
              onSelect={() => select(tab.name)} />
          ))}
        </View>
      )}
      <View style={styles.content}>
        {tabs.map(tab => (visited.has(tab.name) || tab.name === selectedScreenKey) && (
          <View key={tab.name} style={[StyleSheet.absoluteFill, tab.name !== selectedScreenKey && styles.hidden]}
            pointerEvents={tab.name === selectedScreenKey ? 'box-none' : 'none'}>
            <ScreenContent options={tab.options ?? {}} contentRenderer={tab.contentRenderer} />
          </View>
        ))}
      </View>
    </View>
  );
}

function Tab({name, options, isFocused, onSelect}) {
  const shared = useSharedScreenProps({name, options, isFocused});
  const [focused, setFocused] = useState(false);
  const label = options.labelStyle ?? {};
  const selectedLabel = options.selectedLabelStyle ?? {};
  const color = isFocused
    ? selectedLabel.color ?? label.color ?? options.tintColor ?? '#ffffff'
    : label.color ?? '#aeb6bf';
  const iconColor = isFocused ? options.selectedIconColor ?? options.iconColor ?? options.tintColor ?? color : options.iconColor ?? color;
  const icon = (isFocused && shared.selectedIcon) || shared.icon;
  // the focus ring in the selected label's colour: it stands out on the bar, light or dark
  const ring = selectedLabel.color ?? label.color ?? options.tintColor ?? '#ffffff';
  const source = icon && 'src' in icon ? icon.src : null;
  return (
    <Pressable onPress={onSelect} disabled={options.disabled} onFocus={() => setFocused(true)} onBlur={() => setFocused(false)}
      accessibilityRole="tab" accessibilityState={{selected: isFocused, disabled: !!options.disabled}}
      accessibilityLabel={shared.options.tabBarItemAccessibilityLabel ?? shared.title}
      style={[styles.tab, isFocused && {backgroundColor: options.indicatorColor ?? 'rgba(255,255,255,0.14)'},
        focused && [styles.focused, {borderColor: ring}], options.disabled && styles.disabled]}>
      {source != null && (
        <Image source={source} style={[styles.icon, icon.renderingMode !== 'original' && {tintColor: iconColor}]} />
      )}
      {!options.hiddenTitle && (
        <Text numberOfLines={1} style={[styles.label, label, isFocused && selectedLabel, {color}]}>{shared.title}</Text>
      )}
      {options.badgeValue != null && (
        <View style={[styles.badge, options.badgeBackgroundColor != null && {backgroundColor: options.badgeBackgroundColor}]}>
          <Text style={[styles.badgeText, options.badgeTextColor != null && {color: options.badgeTextColor}]}>{options.badgeValue}</Text>
        </View>
      )}
    </Pressable>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1},
  bar: {flexDirection: 'row', justifyContent: 'center', gap: 16, paddingVertical: 14, paddingHorizontal: 48},
  tab: {flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 28, height: 60, borderRadius: 30,
    borderWidth: 3, borderColor: 'transparent'},
  focused: {transform: [{scale: 1.06}]},
  disabled: {opacity: 0.4},
  icon: {width: 32, height: 32},
  label: {fontSize: 26, fontWeight: '500'},
  badge: {minWidth: 26, height: 26, borderRadius: 13, paddingHorizontal: 7, backgroundColor: '#e5484d', alignItems: 'center',
    justifyContent: 'center'},
  badgeText: {fontSize: 16, color: '#fff', fontWeight: '600'},
  content: {flex: 1},
  hidden: {display: 'none'},
});
