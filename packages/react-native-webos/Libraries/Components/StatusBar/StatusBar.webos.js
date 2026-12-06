// StatusBar on webOS: a TV has no status bar. The component renders nothing and its static API
// (setHidden, setBarStyle, the stack entries, ...) does nothing; currentHeight is 0. React Native's
// own asks the Android or iOS StatusBarManager native module, missing here, as soon as a library
// reads StatusBar.currentHeight at load.
import React from 'react';

export default class StatusBar extends React.Component {
  static currentHeight = 0;
  static setHidden() {}
  static setBarStyle() {}
  static setNetworkActivityIndicatorVisible() {}
  static setBackgroundColor() {}
  static setTranslucent() {}
  static pushStackEntry(props) { return {...props}; }
  static popStackEntry() {}
  static replaceStackEntry(entry, props) { return {...props}; }
  render() {
    return null;
  }
}
