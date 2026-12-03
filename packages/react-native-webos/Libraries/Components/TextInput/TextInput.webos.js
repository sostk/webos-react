// <TextInput> for webOS.
//
// An input rendered natively, single-line or `multiline` (wrapped; grows with its text, or
// `numberOfLines` high and scrolled to the caret). On a TV it is a focusable item like any other:
// the D-pad focuses it (onFocus/onBlur), OK opens the TV's on-screen keyboard, BACK closes it
// (onEndEditing). Enter follows `submitBehavior` as on the other platforms: single-line
// 'blurAndSubmit' by default (onSubmitEditing, keyboard closes), multiline 'newline'.
//
// `value` makes it controlled, with React Native's usual protocol: native reports each change with
// an event count, and the `text` it receives back with mostRecentEventCount >= that count wins.
//
// While editing there is a caret: the keyboard's cursor keys (or a USB keyboard's arrows,
// Home/End, Shift to select) move it, a Magic Remote click places it, typing replaces the
// selection. `selection`, `setSelection()` and `onSelectionChange` work as on the other platforms
// (UTF-16 offsets).
import * as React from 'react';
import {useCallback, useLayoutEffect, useMemo, useRef, useState} from 'react';
import StyleSheet from '../../StyleSheet/StyleSheet';
import TextInputState from './TextInputState';
import WebOSTextInputNativeComponent, {Commands} from './WebOSTextInputNativeComponent';

// as React Native resolves it: submitBehavior, else the older blurOnSubmit, else by multiline
function resolveSubmitBehavior(submitBehavior, blurOnSubmit, multiline) {
  if (submitBehavior != null) return submitBehavior;
  if (blurOnSubmit != null) return blurOnSubmit ? 'blurAndSubmit' : multiline ? 'newline' : 'submit';
  return multiline ? 'newline' : 'blurAndSubmit';
}

function TextInputImpl(props, forwardedRef) {
  const {
    value,
    defaultValue,
    onChange,
    onChangeText,
    onSubmitEditing,
    onEndEditing,
    onSelectionChange,
    selection,
    onFocus,
    onBlur,
    editable = true,
    readOnly,
    style,
    placeholderTextColor,
    selectionColor,
    secureTextEntry = false,
    maxLength,
    autoFocus = false,
    focusable = true,
    multiline = false,
    numberOfLines,
    rows,
    submitBehavior,
    blurOnSubmit,
    ...rest
  } = props;

  const hostRef = useRef(null);
  const eventCountRef = useRef(0);
  const [mostRecentEventCount, setMostRecentEventCount] = useState(0);
  const [nativeText, setNativeText] = useState(value ?? defaultValue ?? '');
  const text = typeof value === 'string' ? value : nativeText;

  useLayoutEffect(() => {
    const instance = hostRef.current;
    if (instance == null) return undefined;
    TextInputState.registerInput(instance);
    if (autoFocus) TextInputState.focusTextInput(instance);
    return () => {
      TextInputState.unregisterInput(instance);
      if (TextInputState.currentlyFocusedInput() === instance) TextInputState.blurInput(instance);
    };
  }, [autoFocus]);

  const setRef = useCallback(
    instance => {
      hostRef.current = instance;
      if (instance != null) {
        // TextInput's imperative API, on the host instance like the other platforms
        instance.clear = () => Commands.setTextAndSelection(instance, eventCountRef.current, '', 0, 0);
        instance.isFocused = () => TextInputState.currentlyFocusedInput() === instance;
        instance.getNativeRef = () => instance;
        instance.setSelection = (start, end = start) =>
          Commands.setTextAndSelection(instance, eventCountRef.current, null, start, end);
      }
      if (typeof forwardedRef === 'function') forwardedRef(instance);
      else if (forwardedRef != null) forwardedRef.current = instance;
    },
    [forwardedRef],
  );

  const handleChange = useCallback(
    event => {
      const {text: newText, eventCount} = event.nativeEvent;
      eventCountRef.current = eventCount;
      onChange?.(event);
      onChangeText?.(newText);
      setNativeText(newText);
      setMostRecentEventCount(eventCount);
    },
    [onChange, onChangeText],
  );

  // a `selection` prop applies when it changes (like the other platforms: then the user moves it)
  const selectionStart = selection?.start;
  const selectionEnd = selection?.end ?? selectionStart;
  useLayoutEffect(() => {
    if (selectionStart == null || hostRef.current == null) return;
    Commands.setTextAndSelection(hostRef.current, eventCountRef.current, null, selectionStart, selectionEnd);
  }, [selectionStart, selectionEnd]);

  const handleFocus = useCallback(
    event => {
      TextInputState.focusInput(hostRef.current);
      onFocus?.(event);
    },
    [onFocus],
  );
  const handleBlur = useCallback(
    event => {
      TextInputState.blurInput(hostRef.current);
      onBlur?.(event);
    },
    [onBlur],
  );

  const flatStyle = useMemo(() => StyleSheet.flatten([styles.default, style]), [style]);

  return (
    <WebOSTextInputNativeComponent
      {...rest}
      ref={setRef}
      style={flatStyle}
      text={text}
      mostRecentEventCount={mostRecentEventCount}
      editable={readOnly != null ? !readOnly : editable}
      focusable={focusable}
      placeholderTextColor={placeholderTextColor}
      selectionColor={selectionColor}
      secureTextEntry={secureTextEntry}
      maxLength={maxLength}
      multiline={multiline}
      numberOfLines={multiline ? rows ?? numberOfLines ?? 0 : 0}
      submitBehavior={resolveSubmitBehavior(submitBehavior, blurOnSubmit, multiline)}
      onChange={handleChange}
      onSubmitEditing={onSubmitEditing}
      onEndEditing={onEndEditing}
      onSelectionChange={onSelectionChange}
      onFocus={handleFocus}
      onBlur={handleBlur}
    />
  );
}

const styles = StyleSheet.create({
  default: {paddingHorizontal: 8, paddingVertical: 6},
});

const TextInput = React.forwardRef(TextInputImpl);
TextInput.displayName = 'TextInput';
TextInput.State = TextInputState;

export default TextInput;
