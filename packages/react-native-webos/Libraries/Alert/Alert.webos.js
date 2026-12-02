// Alert for webOS: a native modal dialog (WebOSAlert) driven by the remote.
//   Left/Right choose a button, OK confirms, BACK picks the 'cancel' button (or dismisses when
//   `cancelable`, calling options.onDismiss).
//   Alert.prompt adds a text field: it opens with the TV keyboard up; the keyboard's Enter confirms
//   with the last non-cancel button, BACK closes the keyboard, Up/Down move between the field and
//   the buttons.
import * as TurboModuleRegistry from '../TurboModule/TurboModuleRegistry';

const NativeWebOSAlert = TurboModuleRegistry.get('WebOSAlert');

function show(spec, list, options, withText) {
  if (NativeWebOSAlert == null) {
    console.warn('Alert:', spec.title, spec.message);
    return;
  }
  NativeWebOSAlert.show(
    {
      ...spec,
      buttons: list.map(b => String(b?.text ?? 'OK')),
      cancelIndex: list.findIndex(b => b?.style === 'cancel'),
      destructive: list.map((b, i) => (b?.style === 'destructive' ? i : -1)).filter(i => i >= 0),
      cancelable: options?.cancelable ?? true,
    },
    (index, text) => {
      if (index >= 0) {
        if (withText) list[index]?.onPress?.(text);
        else list[index]?.onPress?.();
      } else {
        options?.onDismiss?.();
      }
    },
  );
}

class Alert {
  static alert(title, message, buttons, options) {
    const list = buttons && buttons.length > 0 ? buttons : [{text: 'OK'}];
    show({title: title ?? '', message: message ?? ''}, list, options, false);
  }

  // As on iOS: Alert.prompt(title, message?, callbackOrButtons?, type = 'plain-text', defaultValue?,
  // keyboardType?, options?). A callback becomes Cancel + OK; each button's onPress gets the text.
  // type 'secure-text' shows bullets; 'login-password' (two fields) is shown as 'secure-text'
  // and its buttons get {login: '', password}.
  static prompt(title, message, callbackOrButtons, type = 'plain-text', defaultValue, keyboardType, options) {
    let list;
    if (typeof callbackOrButtons === 'function') {
      list = [{text: 'Cancel', style: 'cancel'}, {text: 'OK', onPress: callbackOrButtons}];
    } else if (Array.isArray(callbackOrButtons) && callbackOrButtons.length > 0) {
      list = callbackOrButtons;
    } else {
      list = [{text: 'Cancel', style: 'cancel'}, {text: 'OK'}];
    }
    if (type === 'login-password') {
      console.warn("Alert.prompt: 'login-password' has one (password) field on webOS");
      list = list.map(b => ({...b, onPress: b?.onPress && (text => b.onPress({login: '', password: text}))}));
    }
    show(
      {
        title: title ?? '',
        message: message ?? '',
        prompt: true,
        secure: type === 'secure-text' || type === 'login-password',
        defaultValue: defaultValue == null ? '' : String(defaultValue),
      },
      list,
      options,
      true,
    );
  }
}

export default Alert;
