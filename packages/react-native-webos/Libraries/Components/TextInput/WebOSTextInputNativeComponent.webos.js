// The webOS TextInput host component (C++: runtime/src/components/textinput).
import * as NativeComponentRegistry from '../../NativeComponent/NativeComponentRegistry';
import {createViewConfig} from '../../NativeComponent/ViewConfig';
import codegenNativeCommands from '../../Utilities/codegenNativeCommands';
import processColor from '../../StyleSheet/processColor';

const color = {process: processColor};

export const Commands = codegenNativeCommands({
  supportedCommands: ['focus', 'blur', 'setTextAndSelection'],
});

export default NativeComponentRegistry.get('WebOSTextInput', () =>
  createViewConfig({
    uiViewClassName: 'WebOSTextInput',
    bubblingEventTypes: {
      // bubbling in RN's base view config, so it must be bubbling here too
      topChange: {phasedRegistrationNames: {bubbled: 'onChange', captured: 'onChangeCapture'}},
    },
    directEventTypes: {
      topSubmitEditing: {registrationName: 'onSubmitEditing'},
      topEndEditing: {registrationName: 'onEndEditing'},
      topSelectionChange: {registrationName: 'onSelectionChange'},
    },
    validAttributes: {
      text: true,
      placeholder: true,
      placeholderTextColor: color,
      selectionColor: color,
      secureTextEntry: true,
      editable: true,
      maxLength: true,
      mostRecentEventCount: true,
      autoFocus: true,
      multiline: true,
      numberOfLines: true,
      submitBehavior: true,
      color,
      fontSize: true,
      fontWeight: true,
      fontStyle: true,
      fontFamily: true,
      letterSpacing: true,
      lineHeight: true,
      textAlign: true,
      textTransform: true,
      textShadowColor: color,
      textShadowOffset: true,
      textShadowRadius: true,
    },
  }),
);
