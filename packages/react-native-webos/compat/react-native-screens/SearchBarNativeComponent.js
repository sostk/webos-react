// react-native-screens' native search bar (headerSearchBarOptions) for webOS: a text field in the
// header, reached with the remote (it takes focus like any TextInput; OK opens the TV keyboard).
// Sends the native one's events: onChangeText, onSearchFocus/Blur, onOpen/onClose (with focus),
// onSearchButtonPress (the keyboard's submit), onCancelButtonPress (cancelSearch); and takes its
// commands: focus, blur, clearText, setText, cancelSearch, toggleCancelButton. A Cancel button
// beside the field (reached with RIGHT) shows while it has text, or as toggleCancelButton(flag)
// last said; it cancels the search. Swapped in by react-native-webos/metro.
import React, {forwardRef, useImperativeHandle, useRef, useState} from 'react';
import {Pressable, StyleSheet, Text, TextInput, View} from 'react-native';

const SearchBar = forwardRef(function SearchBar(props, ref) {
  const {placeholder, textColor, hintTextColor, barTintColor, tintColor, autoCapitalize, inputType, autoFocus,
    onChangeText, onSearchFocus, onSearchBlur, onSearchButtonPress, onCancelButtonPress, onOpen, onClose, style} = props;
  const input = useRef(null);
  const [text, setText] = useState('');
  const [cancelShown, setCancelShown] = useState(null); // toggleCancelButton's flag (null: while there is text)
  const event = t => ({nativeEvent: {text: t}});
  const change = t => { setText(t); onChangeText?.(event(t)); };
  useImperativeHandle(ref, () => ({
    focus: () => input.current?.focus(),
    blur: () => input.current?.blur(),
    clearText: () => change(''),
    setText: t => change(String(t ?? '')),
    toggleCancelButton: flag => setCancelShown(!!flag),
    cancelSearch: cancel,
  }));
  function cancel() { change(''); input.current?.blur(); onCancelButtonPress?.(event('')); }
  const showCancel = cancelShown ?? text !== '';
  return (
    <View style={styles.row}>
    <TextInput ref={input} value={text} onChangeText={change} placeholder={placeholder ?? 'Search'}
      placeholderTextColor={hintTextColor ?? '#8a94a3'} autoFocus={autoFocus}
      autoCapitalize={autoCapitalize === 'systemDefault' ? undefined : autoCapitalize}
      keyboardType={inputType === 'number' ? 'numeric' : inputType === 'email' ? 'email-address' : inputType === 'phone' ? 'phone-pad' : 'default'}
      returnKeyType="search"
      onFocus={() => { onSearchFocus?.(event(text)); onOpen?.(event(text)); }}
      onBlur={() => { onSearchBlur?.(event(text)); onClose?.(event(text)); }}
      onSubmitEditing={() => onSearchButtonPress?.(event(text))}
      style={[styles.field, barTintColor && {backgroundColor: barTintColor}, {color: textColor ?? tintColor ?? '#e8eef5'}, style]} />
    {showCancel && (
      <Pressable onPress={cancel} accessibilityRole="button" style={({focused}) => [styles.cancel, focused && styles.cancelFocused]}>
        {({focused}) => <Text style={[styles.cancelText, {color: focused ? '#000' : tintColor ?? textColor ?? '#e8eef5'}]}>Cancel</Text>}
      </Pressable>
    )}
    </View>
  );
});

const call = name => (instance, ...args) => instance?.[name]?.(...args);
// (exported by another name first: React Native's codegen Babel plugin reserves `export const Commands`)
const SearchBarCommands = {
  blur: call('blur'), focus: call('focus'), clearText: call('clearText'), setText: call('setText'),
  toggleCancelButton: call('toggleCancelButton'), cancelSearch: call('cancelSearch'),
};

const styles = StyleSheet.create({
  row: {flexDirection: 'row', alignItems: 'center', gap: 12},
  cancel: {height: 56, paddingHorizontal: 24, borderRadius: 28, justifyContent: 'center'},
  cancelFocused: {backgroundColor: '#fff'},
  cancelText: {fontSize: 26},
  field: {width: 480, height: 56, borderRadius: 28, paddingHorizontal: 24, fontSize: 26, backgroundColor: 'rgba(127,127,127,0.25)'},
});

export {SearchBarCommands as Commands};
export default SearchBar;
