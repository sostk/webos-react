// Text for webOS: React Native's, with `aria-live` passed on as `accessibilityLiveRegion`, as
// React Native's View does (its Text drops it), so Audio Guidance says the text when it changes:
//
//   <Text aria-live="polite">{status}</Text>
import * as React from 'react';
import Text from './Text'; // react-native's (see metro.js)

function WebOSText(props) {
  const live = props['aria-live'];
  if (live === undefined || props.accessibilityLiveRegion !== undefined) return <Text {...props} />;
  return <Text {...props} accessibilityLiveRegion={live === 'off' ? 'none' : live} />;
}
WebOSText.displayName = 'Text';

export default WebOSText;
