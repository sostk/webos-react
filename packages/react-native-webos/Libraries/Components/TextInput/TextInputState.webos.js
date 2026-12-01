// TextInputState for webOS: which input is focused, and focus()/blur() of TextInput host
// instances (ReactNativeElement.focus/blur call focusTextInput/blurTextInput).
import {Commands} from './WebOSTextInputNativeComponent';

const {findNodeHandle} = require('../../ReactNative/RendererProxy');

let currentlyFocusedInputRef = null;
const inputs = new Set();

function currentlyFocusedInput() {
  return currentlyFocusedInputRef;
}
function currentlyFocusedField() {
  return findNodeHandle(currentlyFocusedInputRef);
}
function focusInput(textField) {
  if (textField != null) currentlyFocusedInputRef = textField;
}
function blurInput(textField) {
  if (currentlyFocusedInputRef === textField && textField != null) currentlyFocusedInputRef = null;
}
function focusField() {}
function blurField() {}

// Opens the TV keyboard on the input.
function focusTextInput(textField) {
  if (textField == null || typeof textField === 'number') return;
  focusInput(textField);
  Commands.focus(textField);
}
function blurTextInput(textField) {
  if (textField == null || typeof textField === 'number') return;
  if (currentlyFocusedInputRef === textField) {
    blurInput(textField);
    Commands.blur(textField);
  }
}
function registerInput(textField) {
  if (typeof textField !== 'number') inputs.add(textField);
}
function unregisterInput(textField) {
  if (typeof textField !== 'number') inputs.delete(textField);
}
function isTextInput(textField) {
  return typeof textField !== 'number' && inputs.has(textField);
}

export default {
  currentlyFocusedInput,
  focusInput,
  blurInput,
  currentlyFocusedField,
  focusField,
  blurField,
  focusTextInput,
  blurTextInput,
  registerInput,
  unregisterInput,
  isTextInput,
};
