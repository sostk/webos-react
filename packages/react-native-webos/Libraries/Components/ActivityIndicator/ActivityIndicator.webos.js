// ActivityIndicator on webOS: a ring of dots fading round, turned by the native animation driver
// (no native spinner view). Same props as on the other platforms: animating, color (default gray,
// as on iOS), hidesWhenStopped, size ('small' 20, 'large' 36, or a number).
import * as React from 'react';
import Animated from '../../Animated/Animated';
import Easing from '../../Animated/Easing';
import StyleSheet from '../../StyleSheet/StyleSheet';
import View from '../View/View';

const GRAY = '#999999';
const DOTS = 8;

const ActivityIndicator = React.forwardRef(function ActivityIndicator(
  {animating = true, color = GRAY, hidesWhenStopped = true, onLayout, size = 'small', style, ...rest},
  ref,
) {
  const px = typeof size === 'number' ? size : size === 'large' ? 36 : 20;
  const turn = React.useRef(new Animated.Value(0)).current;
  React.useEffect(() => {
    if (!animating) return undefined;
    turn.setValue(0);
    const loop = Animated.loop(Animated.timing(turn, {toValue: 1, duration: 900, easing: Easing.linear, useNativeDriver: true}));
    loop.start();
    return () => loop.stop();
  }, [animating, turn]);
  const dot = Math.max(2, Math.round(px * 0.2));
  const radius = (px - dot) / 2;
  const dots = [];
  for (let i = 0; i < DOTS; i++) {
    const a = (i / DOTS) * 2 * Math.PI;
    dots.push(
      <View
        key={i}
        style={{
          position: 'absolute',
          width: dot,
          height: dot,
          borderRadius: dot / 2,
          backgroundColor: color,
          opacity: 0.15 + (0.85 * (i + 1)) / DOTS,
          left: radius + radius * Math.sin(a),
          top: radius - radius * Math.cos(a),
        }}
      />,
    );
  }
  const rotate = turn.interpolate({inputRange: [0, 1], outputRange: ['0deg', '360deg']});
  return (
    <View
      ref={ref}
      onLayout={onLayout}
      accessibilityRole="progressbar"
      style={[styles.container, style]}
      {...rest}>
      <Animated.View
        style={{width: px, height: px, opacity: !animating && hidesWhenStopped ? 0 : 1, transform: [{rotate}]}}>
        {dots}
      </Animated.View>
    </View>
  );
});

ActivityIndicator.displayName = 'ActivityIndicator';

const styles = StyleSheet.create({
  container: {alignItems: 'center', justifyContent: 'center'},
});

export default ActivityIndicator;
