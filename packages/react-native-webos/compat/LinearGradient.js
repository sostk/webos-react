// A linear gradient view for webOS, behind react-native-linear-gradient and expo-linear-gradient:
// drawn by the runtime's CSS gradients (experimental_backgroundImage). Their start / end points
// (fractions of the box) become the CSS gradient line's angle and the stops' positions along it,
// which needs the box's size (from onLayout; vertical until then).
import React, {forwardRef, useState} from 'react';
import {View, processColor} from 'react-native';

function cssColor(c) {
  if (typeof c === 'number' || (typeof c === 'string' && /^\d+$/.test(c))) {
    const n = Number(c) >>> 0; // 0xAARRGGBB
    return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${((n >>> 24) / 255).toFixed(3)})`;
  }
  if (typeof c === 'string') return c;
  const n = processColor(c); // a PlatformColor or other object
  return typeof n === 'number' ? cssColor(n) : 'transparent';
}

const point = (p, fallback) => (Array.isArray(p) ? {x: p[0], y: p[1]} : p && typeof p === 'object' ? {x: p.x ?? fallback.x, y: p.y ?? fallback.y} : fallback);

export function gradientCss({colors, locations, start, end, useAngle, angle = 0}, size) {
  const list = (colors ?? []).map(cssColor);
  if (list.length === 0) return undefined;
  if (list.length === 1) list.push(list[0]);
  const locs = locations && locations.length === list.length ? locations : list.map((_, i) => i / (list.length - 1));
  if (useAngle) {
    // react-native-linear-gradient: CSS's angle (0 = up, clockwise), stops along the CSS line
    return `linear-gradient(${angle}deg, ${list.map((c, i) => `${c} ${(locs[i] * 100).toFixed(2)}%`).join(', ')})`;
  }
  const s = point(start, {x: 0.5, y: 0}), e = point(end, {x: 0.5, y: 1});
  const w = size?.width || 1, h = size?.height || 1;
  const dx = (e.x - s.x) * w, dy = (e.y - s.y) * h;
  if (dx === 0 && dy === 0) return `linear-gradient(${list[list.length - 1]}, ${list[list.length - 1]})`;
  const deg = (Math.atan2(dx, -dy) * 180) / Math.PI;
  // CSS's gradient line: through the centre, long enough to reach the corners
  const rad = (deg * Math.PI) / 180, ux = Math.sin(rad), uy = -Math.cos(rad);
  const length = Math.abs(w * ux) + Math.abs(h * uy);
  const along = p => ((p.x * w - w / 2) * ux + (p.y * h - h / 2) * uy) / length + 0.5;
  const t0 = along(s), t1 = along(e);
  const stops = list.map((c, i) => `${c} ${((t0 + locs[i] * (t1 - t0)) * 100).toFixed(2)}%`);
  return `linear-gradient(${deg.toFixed(2)}deg, ${stops.join(', ')})`;
}

const LinearGradient = forwardRef(function LinearGradient(
  {colors, locations, start, end, useAngle, angle, angleCenter, dither, style, onLayout, children, ...rest}, ref) {
  const [size, setSize] = useState(null);
  return (
    <View ref={ref} {...rest}
          style={[style, {experimental_backgroundImage: gradientCss({colors, locations, start, end, useAngle, angle}, size)}]}
          onLayout={e => {
            const {width, height} = e.nativeEvent.layout;
            if (!size || size.width !== width || size.height !== height) setSize({width, height});
            onLayout?.(e);
          }}>
      {children}
    </View>
  );
});

export default LinearGradient;
