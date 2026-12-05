// View on webOS: react-native's own, with Android's `elevation` drawn as the shadow Android would
// cast. React Native's C++ props drop elevation outside Android, so it is turned into boxShadow
// here: a key shadow below the view and a tighter ambient one, in `shadowColor` when set. As on
// Android, only a view with a background casts one, and an explicit boxShadow wins. A view that
// also sets iOS's shadowOpacity keeps that shadow (it is drawn already; not both).
import View from './View'; // react-native's own (metro.js: a variant importing its original)
import flattenStyle from '../../StyleSheet/flattenStyle';
import processColor from '../../StyleSheet/processColor';
import * as React from 'react';

function elevationShadows(e, color) {
  let r = 0, g = 0, b = 0, a = 1;
  const c = color != null ? processColor(color) : null;
  if (typeof c === 'number') {
    a = ((c >>> 24) & 255) / 255; r = (c >>> 16) & 255; g = (c >>> 8) & 255; b = c & 255;
  }
  const rgba = k => `rgba(${r},${g},${b},${+(a * k).toFixed(3)})`;
  return [
    {offsetX: 0, offsetY: e * 0.6, blurRadius: e * 1.2, spreadDistance: 0, color: rgba(0.3)},
    {offsetX: 0, offsetY: e * 0.1, blurRadius: e * 0.6, spreadDistance: 0, color: rgba(0.15)},
  ];
}

function WebOSView(props) {
  const style = props.style;
  if (style == null) return <View {...props} />;
  const flat = flattenStyle(style);
  const e = flat?.elevation;
  if (!(e > 0) || flat.boxShadow != null || flat.shadowOpacity > 0 || flat.backgroundColor == null ||
      flat.backgroundColor === 'transparent') {
    return <View {...props} />;
  }
  return <View {...props} style={[style, {boxShadow: elevationShadows(e, flat.shadowColor)}]} />;
}
WebOSView.displayName = 'View';

export default WebOSView;
