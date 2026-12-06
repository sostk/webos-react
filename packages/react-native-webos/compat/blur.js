// expo-blur's and @react-native-community/blur's BlurView for webOS: the runtime blurs a view's
// own content (filter: blur()) but not what is behind it, so a BlurView is a tinted veil, as
// opaque as its intensity asks (expo: intensity 0-100, tint; community: blurAmount, blurType).
import React, {forwardRef} from 'react';
import {View} from 'react-native';

const LIGHT = ['light', 'extraLight', 'xlight', 'prominent', 'regular', 'chromeMaterialLight', 'materialLight',
  'thickMaterialLight', 'thinMaterialLight', 'ultraThinMaterialLight', 'systemMaterialLight', 'systemThickMaterialLight',
  'systemThinMaterialLight', 'systemUltraThinMaterialLight', 'systemChromeMaterialLight'];

function veil(tint, amount) {
  const a = Math.max(0, Math.min(1, amount));
  return LIGHT.includes(tint) ? `rgba(255,255,255,${(0.15 + 0.55 * a).toFixed(3)})` : `rgba(12,14,18,${(0.35 + 0.5 * a).toFixed(3)})`;
}

export const BlurView = forwardRef(function BlurView(props, ref) {
  const {intensity, tint, blurAmount, blurType, reducedTransparencyFallbackColor, overlayColor, experimentalBlurMethod,
    blurReductionFactor, style, children, ...rest} = props;
  const amount = intensity != null ? intensity / 100 : blurAmount != null ? blurAmount / 32 : 0.5;
  return (
    <View ref={ref} {...rest} style={[{backgroundColor: overlayColor ?? veil(tint ?? blurType ?? 'dark', amount)}, style]}>
      {children}
    </View>
  );
});
export const VibrancyView = BlurView;
export const BlurTargetView = View;
export default BlurView;
