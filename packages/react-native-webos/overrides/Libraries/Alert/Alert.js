// Alert for webOS: a native modal dialog (WebOSAlert) driven by the remote.
//   Left/Right choose a button, OK confirms, BACK picks the 'cancel' button (or dismisses when
//   `cancelable`, calling options.onDismiss).
import * as TurboModuleRegistry from '../TurboModule/TurboModuleRegistry';

const NativeWebOSAlert = TurboModuleRegistry.get('WebOSAlert');

class Alert {
  static alert(title, message, buttons, options) {
    const list = buttons && buttons.length > 0 ? buttons : [{text: 'OK'}];
    if (NativeWebOSAlert == null) {
      console.warn('Alert:', title, message);
      return;
    }
    NativeWebOSAlert.show(
      {
        title: title ?? '',
        message: message ?? '',
        buttons: list.map(b => String(b?.text ?? 'OK')),
        cancelIndex: list.findIndex(b => b?.style === 'cancel'),
        destructive: list.map((b, i) => (b?.style === 'destructive' ? i : -1)).filter(i => i >= 0),
        cancelable: options?.cancelable ?? true,
      },
      index => {
        if (index >= 0) list[index]?.onPress?.();
        else options?.onDismiss?.();
      },
    );
  }

  static prompt(title, message, callbackOrButtons) {
    console.warn('Alert.prompt is not supported on webOS yet; use a TextInput.');
  }
}

export default Alert;
