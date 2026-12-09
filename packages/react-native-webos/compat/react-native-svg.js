// react-native-svg on webOS. The library's own views (RNSVG*) take props already converted for its
// iOS/Android renderers; here its API is implemented again on two webOS host views: <Svg> is a
// WebOSSvgView and every element under it a WebOSSvgNode carrying its SVG tag and attributes. The
// runtime rebuilds the document from them and ThorVG (libthorvg.so, packaged for apps that depend
// on react-native-svg) draws it into a texture at the view's size, again only when it changes.
// Elements are real React components, so a component of the app's own inside <Svg> works, and so
// does Animated (JS-driven) on their props.
//
// Supported: Svg, G, Path, Rect, Circle, Ellipse, Line, Polyline, Polygon, Text, TSpan, Defs, Use,
// Symbol, LinearGradient, RadialGradient, Stop, ClipPath, Mask, Pattern, Marker, TextPath, and SvgXml /
// SvgUri / SvgCss / SvgCssUri (whole documents, CSS <style> included), Image (http(s), bundled, data:; PNG and
// JPEG), filters (blur, drop shadows). Not drawn: ForeignObject, other filter primitives
// (accepted, so apps using them still render the rest).
import React, {Component, forwardRef, useEffect, useState} from 'react';
import {Image as RNImage, Pressable, StyleSheet, processColor} from 'react-native';
import {SvgView, SvgNode} from '../Libraries/Components/Svg/WebOSSvgNativeComponent.webos.js';

// --- props -> SVG attribute text

const escapeAttr = v => String(v).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/"/g, '&quot;');
const escapeText = v => String(v).replace(/&/g, '&amp;').replace(/</g, '&lt;');

const ATTR = {
  fillOpacity: 'fill-opacity', fillRule: 'fill-rule', clipRule: 'clip-rule', clipPath: 'clip-path',
  strokeWidth: 'stroke-width', strokeOpacity: 'stroke-opacity', strokeLinecap: 'stroke-linecap',
  strokeLinejoin: 'stroke-linejoin', strokeDasharray: 'stroke-dasharray', strokeDashoffset: 'stroke-dashoffset',
  strokeMiterlimit: 'stroke-miterlimit', stopColor: 'stop-color', stopOpacity: 'stop-opacity',
  fontSize: 'font-size', fontFamily: 'font-family', fontWeight: 'font-weight', fontStyle: 'font-style',
  fontVariant: 'font-variant', fontStretch: 'font-stretch', textAnchor: 'text-anchor',
  letterSpacing: 'letter-spacing', wordSpacing: 'word-spacing', textDecoration: 'text-decoration',
  dominantBaseline: 'dominant-baseline', alignmentBaseline: 'alignment-baseline', baselineShift: 'baseline-shift',
  markerStart: 'marker-start', markerMid: 'marker-mid', markerEnd: 'marker-end', vectorEffect: 'vector-effect',
  floodColor: 'flood-color', floodOpacity: 'flood-opacity', lightingColor: 'lighting-color',
  xlinkHref: 'xlink:href', href: 'xlink:href',
};
const COLOR = new Set(['fill', 'stroke', 'stopColor', 'color', 'floodColor', 'lightingColor']);
// React Native props that are not SVG attributes (or are turned into transform= below)
const SKIP = new Set([
  'children', 'style', 'transform', 'rotation', 'rotate', 'scale', 'scaleX', 'scaleY', 'origin', 'originX',
  'originY', 'translate', 'translateX', 'translateY', 'skew', 'skewX', 'skewY', 'font', 'pointerEvents',
  'testID', 'nativeID', 'collapsable', 'focusable', 'title', 'responsible', 'disabled', 'delayPressIn',
  'delayPressOut', 'delayLongPress', 'hitSlop', 'onLayout', 'onPress', 'onPressIn', 'onPressOut',
  'onLongPress', 'width', 'height', 'xml', 'uri', 'override', 'onError', 'onLoad', 'fallback',
  'hasTVPreferredFocus', 'unstable_pressDelay',
]);

function color(v) {
  if (typeof v !== 'string' && typeof v !== 'number') return null;
  if (typeof v === 'string') {
    const s = v.trim();
    if (s === 'none' || s === 'currentColor' || s.startsWith('url(')) return s;
    if (s === 'transparent') return 'none';
  }
  const n = processColor(v);
  if (typeof n !== 'number') return typeof v === 'string' ? v : null;
  const a = ((n >>> 24) & 255) / 255, r = (n >>> 16) & 255, g = (n >>> 8) & 255, b = n & 255;
  return a >= 1 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${+a.toFixed(3)})`;
}

const num = v => (typeof v === 'number' ? v : parseFloat(v) || 0);
const angle = v => (typeof v === 'number' ? v : String(v).endsWith('rad') ? (parseFloat(v) * 180) / Math.PI : parseFloat(v) || 0);
const pair = (v, a, b) => (Array.isArray(v) ? [v[0], v[1] ?? v[0]] : v == null ? [a, b] : typeof v === 'string' ? (s => [s[0], s[1] ?? s[0]])(v.split(/[\s,]+/).map(Number)) : [v, v]);

// RN-style transforms ([{rotate: '45deg'}, ...], a 6-number matrix, an object) or SVG text, plus
// react-native-svg's own props (rotation, scale, origin, translate, x/y on G), as SVG text
function transformOf(p, isGroup) {
  const out = [];
  const t = p.transform;
  if (typeof t === 'string') out.push(t);
  else if (Array.isArray(t) && t.length === 6 && t.every(x => typeof x === 'number')) out.push(`matrix(${t.join(' ')})`);
  else if (Array.isArray(t)) {
    for (const step of t) {
      const [k, v] = Object.entries(step || {})[0] || [];
      if (k === 'translateX') out.push(`translate(${num(v)} 0)`);
      else if (k === 'translateY') out.push(`translate(0 ${num(v)})`);
      else if (k === 'translate') out.push(`translate(${pair(v, 0, 0).join(' ')})`);
      else if (k === 'scale') out.push(`scale(${num(v)})`);
      else if (k === 'scaleX') out.push(`scale(${num(v)} 1)`);
      else if (k === 'scaleY') out.push(`scale(1 ${num(v)})`);
      else if (k === 'rotate' || k === 'rotateZ') out.push(`rotate(${angle(v)})`);
      else if (k === 'skewX') out.push(`skewX(${angle(v)})`);
      else if (k === 'skewY') out.push(`skewY(${angle(v)})`);
      else if (k === 'matrix' && Array.isArray(v)) out.push(v.length === 6 ? `matrix(${v.join(' ')})` : `matrix(${[v[0], v[1], v[4], v[5], v[12], v[13]].join(' ')})`);
    }
  } else if (t && typeof t === 'object') Object.assign(p = {...p}, t);
  // react-native-svg's props, applied as it does: translate, then about the origin rotate/scale/skew
  const [tx, ty] = pair(p.translate, num(p.translateX ?? (isGroup ? p.x : 0) ?? 0), num(p.translateY ?? (isGroup ? p.y : 0) ?? 0));
  const [ox, oy] = pair(p.origin, num(p.originX ?? 0), num(p.originY ?? 0));
  const rot = angle(p.rotation ?? (typeof p.rotate !== 'object' ? p.rotate : 0) ?? 0);
  const [sx, sy] = pair(p.scale, num(p.scaleX ?? 1), num(p.scaleY ?? 1));
  const kx = angle(p.skewX ?? 0), ky = angle(p.skewY ?? 0);
  const own = [];
  if (tx || ty) own.push(`translate(${tx} ${ty})`);
  if (rot || sx !== 1 || sy !== 1 || kx || ky) {
    if (ox || oy) own.push(`translate(${ox} ${oy})`);
    if (rot) own.push(`rotate(${rot})`);
    if (sx !== 1 || sy !== 1) own.push(`scale(${sx} ${sy})`);
    if (kx) own.push(`skewX(${kx})`);
    if (ky) own.push(`skewY(${ky})`);
    if (ox || oy) own.push(`translate(${-ox} ${-oy})`);
  }
  return [...own, ...out].join(' ');
}

function attrsOf(props, {group = false, keep = []} = {}) {
  // presentation props given in style (react-native-svg reads them from there too)
  const style = props.style ? StyleSheet.flatten(props.style) : null;
  const p = style ? {...style, ...props} : props;
  const font = p.font && typeof p.font === 'object' ? p.font : null;
  const all = font ? {...font, ...p} : p;
  let s = '';
  for (const key of Object.keys(all)) {
    if ((SKIP.has(key) && !keep.includes(key)) || (group && (key === 'x' || key === 'y'))) continue;
    let v = all[key];
    if (v == null || typeof v === 'function' || typeof v === 'boolean' || typeof v === 'symbol') continue;
    if (key.startsWith('on') || key.startsWith('accessib') || key.startsWith('aria')) continue;
    if (style && key in style && !(key in ATTR) && !COLOR.has(key) && key !== 'opacity') continue; // layout styles
    if (COLOR.has(key)) v = color(v);
    else if (Array.isArray(v)) v = v.flat().join(' ');
    else if (typeof v === 'object') continue;
    if (v == null) continue;
    s += ` ${ATTR[key] ?? key}="${escapeAttr(v)}"`;
  }
  const t = transformOf(p, group);
  if (t) s += ` transform="${escapeAttr(t)}"`;
  return s.slice(1);
}

// --- elements

const NODE_STYLE = {position: 'absolute', width: 0, height: 0};

// onPress and the rest: the element inside a Pressable, which the runtime makes a group of the
// drawing (<g id="rnw<tag>">). Its drawn bounds are its place for the D-pad, and the Magic
// Remote's pointer presses it when it is over the element's shape (fill or stroke).
const PRESS_PROPS = ['onPress', 'onPressIn', 'onPressOut', 'onLongPress'];
function withPress(props, node) {
  if (!PRESS_PROPS.some(k => typeof props[k] === 'function')) return node;
  const {onPress, onPressIn, onPressOut, onLongPress, delayLongPress, delayPressIn, delayPressOut, disabled,
    onFocus, onBlur, hasTVPreferredFocus, testID} = props;
  // for Audio Guidance: its label (else the text drawn inside it: a <Text> is not a text view),
  // role (a button unless it says), hint, state and value
  const label = props.accessibilityLabel ?? props['aria-label'] ?? (textOf(props.children) || undefined);
  return (
    <Pressable style={NODE_STYLE} collapsable={false} focusable={disabled !== true} disabled={disabled}
      onPress={onPress} onPressIn={onPressIn} onPressOut={onPressOut} onLongPress={onLongPress}
      delayLongPress={delayLongPress} unstable_pressDelay={delayPressIn} onFocus={onFocus} onBlur={onBlur}
      hasTVPreferredFocus={hasTVPreferredFocus} accessibilityLabel={label} testID={testID}
      accessibilityRole={props.accessibilityRole ?? props.role ?? 'button'} accessibilityHint={props.accessibilityHint}
      accessibilityState={props.accessibilityState} accessibilityValue={props.accessibilityValue}
      aria-selected={props['aria-selected']} aria-checked={props['aria-checked']} aria-disabled={props['aria-disabled']}
      aria-expanded={props['aria-expanded']} aria-busy={props['aria-busy']}>
      {node}
    </Pressable>
  );
}

// the strings inside an element (TSpan and TextPath children included), joined
function textOf(children) {
  let out = '';
  React.Children.forEach(children, c => {
    if (typeof c === 'string' || typeof c === 'number') out += String(c);
    else if (React.isValidElement(c)) out += textOf(c.props.children);
  });
  return out.trim();
}

function element(tag, opts = {}) {
  const C = forwardRef((props, ref) => withPress(props,
    <SvgNode ref={ref} style={NODE_STYLE} collapsable={false} pointerEvents="none" svgTag={tag}
      svgAttrs={attrsOf(opts.defaults ? {...opts.defaults, ...props} : props, opts)}>
      {props.children}
    </SvgNode>
  ));
  C.displayName = tag[0].toUpperCase() + tag.slice(1);
  return C;
}

export const G = element('g', {group: true});
export const Path = element('path');
export const Rect = element('rect', {keep: ['width', 'height']});
export const Circle = element('circle');
export const Ellipse = element('ellipse');
export const Line = element('line');
export const Polyline = element('polyline');
export const Polygon = element('polygon');
export const Defs = element('defs');
export const Use = element('use', {keep: ['width', 'height']});
export const Symbol = element('symbol');
export const LinearGradient = element('linearGradient', {defaults: {x1: '0%', y1: '0%', x2: '100%', y2: '0%'}});
export const RadialGradient = element('radialGradient');
export const Stop = element('stop');
export const ClipPath = element('clipPath');
export const Mask = element('mask', {keep: ['width', 'height']});
export const Pattern = element('pattern', {keep: ['width', 'height']});
export const Marker = element('marker');
export const Filter = element('filter', {keep: ['width', 'height']});
export const FeBlend = element('feBlend'), FeColorMatrix = element('feColorMatrix'),
  FeComponentTransfer = element('feComponentTransfer'), FeComposite = element('feComposite'),
  FeConvolveMatrix = element('feConvolveMatrix'), FeDiffuseLighting = element('feDiffuseLighting'),
  FeDisplacementMap = element('feDisplacementMap'), FeDistantLight = element('feDistantLight'),
  FeDropShadow = element('feDropShadow'), FeFlood = element('feFlood'), FeFuncA = element('feFuncA'),
  FeFuncB = element('feFuncB'), FeFuncG = element('feFuncG'), FeFuncR = element('feFuncR'),
  FeGaussianBlur = element('feGaussianBlur'), FeImage = element('feImage'), FeMerge = element('feMerge'),
  FeMergeNode = element('feMergeNode'), FeMorphology = element('feMorphology'), FeOffset = element('feOffset'),
  FePointLight = element('fePointLight'), FeSpecularLighting = element('feSpecularLighting'),
  FeSpotLight = element('feSpotLight'), FeTile = element('feTile'), FeTurbulence = element('feTurbulence');

// Text and TSpan: strings among the children are text runs (tagless nodes), kept in order with TSpans.
// xml:space="preserve": JSX has already collapsed the whitespace, and ThorVG's default handling
// would trim the space at the end of a run ("runs on <TSpan>webOS</TSpan>").
function textElement(tag) {
  const C = forwardRef((props, ref) => {
    const kids = React.Children.toArray(props.children).map((c, i) =>
      typeof c === 'string' || typeof c === 'number'
        ? <SvgNode key={`t${i}`} style={NODE_STYLE} collapsable={false} svgTag="" svgText={escapeText(c)} />
        : c);
    return withPress(props,
      <SvgNode ref={ref} style={NODE_STYLE} collapsable={false} pointerEvents="none" svgTag={tag}
        svgAttrs={(tag === 'text' ? 'xml:space="preserve" ' : '') + attrsOf(props)}>
        {kids}
      </SvgNode>
    );
  });
  C.displayName = {text: 'Text', tspan: 'TSpan', textPath: 'TextPath'}[tag];
  return C;
}
export const Text = textElement('text');
export const TSpan = textElement('tspan');
// drawn by the runtime: the characters placed along the path (href) one by one
export const TextPath = textElement('textPath');

let warned = {};
const once = (what, msg) => { if (!warned[what]) { warned[what] = true; console.warn(`react-native-svg on webOS: ${msg}`); } };
export const ForeignObject = props => { once('foreignObject', 'ForeignObject is not drawn'); return null; };
// Image: data: URIs and files (a bundled require('./x.png') is file:// in a release build) go to
// ThorVG as they are; http(s) images are downloaded here and given to it as data: URIs (PNG, JPEG,
// WebP, GIF's first frame, SVG).
const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
function base64(bytes) {
  let out = '';
  for (let i = 0; i < bytes.length; i += 3) {
    const n = (bytes[i] << 16) | ((bytes[i + 1] ?? 0) << 8) | (bytes[i + 2] ?? 0);
    out += B64[(n >> 18) & 63] + B64[(n >> 12) & 63] + (i + 1 < bytes.length ? B64[(n >> 6) & 63] : '=') + (i + 2 < bytes.length ? B64[n & 63] : '=');
  }
  return out;
}
// the image's format from its first bytes
const text = (bytes, from, to) => String.fromCharCode(...bytes.subarray(from, to));
function imageType(bytes) {
  if (bytes[0] === 0x89 && text(bytes, 1, 4) === 'PNG') return 'png';
  if (bytes[0] === 0xff && bytes[1] === 0xd8) return 'jpeg';
  if (text(bytes, 0, 4) === 'RIFF' && text(bytes, 8, 12) === 'WEBP') return 'webp';
  if (text(bytes, 0, 4) === 'GIF8') return 'gif';
  const head = text(bytes, 0, Math.min(bytes.length, 1024));
  return /^\s*(<\?xml|<!--|<!DOCTYPE svg|<svg)/i.test(head) && /<svg[\s>]/i.test(head) ? 'svg+xml' : null;
}
const imageData = new Map(); // uri -> data: URI, or the promise of one (the last 32 kept)
function remoteImage(uri) {
  if (imageData.has(uri)) return imageData.get(uri);
  const p = new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest();
    xhr.open('GET', uri);
    xhr.responseType = 'arraybuffer';
    xhr.onload = () => {
      const bytes = new Uint8Array(xhr.response || []);
      if (xhr.status >= 400 || bytes.length < 4) return reject(new Error(`Image ${uri}: status ${xhr.status}`));
      const type = imageType(bytes);
      if (!type) return reject(new Error(`Image ${uri}: only PNG, JPEG, WebP, GIF and SVG are drawn in an SVG`));
      const data = `data:image/${type};base64,${base64(bytes)}`;
      imageData.set(uri, data);
      if (imageData.size > 32) imageData.delete(imageData.keys().next().value);
      resolve(data);
    };
    xhr.onerror = () => reject(new Error(`Image ${uri}: network error`));
    xhr.send();
  });
  p.catch(() => imageData.delete(uri));
  imageData.set(uri, p);
  return p;
}
export const Image = props => {
  const href = props.href ?? props.xlinkHref;
  const uri = typeof href === 'string' ? href : RNImage.resolveAssetSource(href)?.uri;
  const remote = /^https?:/i.test(uri ?? '');
  const cached = remote ? imageData.get(uri) : uri;
  const [data, setData] = useState(typeof cached === 'string' ? cached : null);
  useEffect(() => {
    if (!remote) return setData(uri ?? null);
    let live = true;
    Promise.resolve(remoteImage(uri)).then(d => live && setData(d), e => {
      if (!live) return;
      setData(null);
      props.onError ? props.onError({nativeEvent: {error: e.message}}) : console.warn(e.message);
    });
    return () => { live = false; };
  }, [uri]);
  useEffect(() => { if (data && props.onLoad) props.onLoad(); }, [data]);
  if (!data) return null;
  return withPress(props, <SvgNode style={NODE_STYLE} collapsable={false} svgTag="image" svgAttrs={attrsOf({...props, href: data}, {keep: ['width', 'height']})} />);
};

export class Shape extends Component {}

// --- the root

const size = v => (v == null ? undefined : typeof v === 'number' || /%$/.test(v) ? v : parseFloat(v) || undefined);

const Svg = forwardRef((props, ref) => {
  const {width, height, style, viewBox, preserveAspectRatio, children, onLayout, focusable, testID, nativeID,
    accessible, accessibilityLabel, accessibilityRole, ...rest} = props;
  const flat = StyleSheet.flatten(style) || {};
  const w = size(width ?? flat.width ?? '100%'), h = size(height ?? flat.height ?? '100%');
  let attrs = attrsOf({...rest, viewBox, preserveAspectRatio});
  // opacity is the view's (so it fades like any view)
  attrs = attrs.replace(/(^| )opacity="[^"]*"/, '');
  return (
    <SvgView ref={ref} style={[{width: w, height: h}, style, rest.opacity != null && {opacity: rest.opacity}]}
      svgAttrs={attrs} onLayout={onLayout} focusable={focusable} testID={testID} nativeID={nativeID}
      accessible={accessible} accessibilityLabel={accessibilityLabel} accessibilityRole={accessibilityRole}>
      {children}
    </SvgView>
  );
});
Svg.displayName = 'Svg';
export {Svg};
export default Svg;

// --- whole documents

function withColor(xml, colorProp) {
  const c = color(colorProp);
  return c ? xml.replace(/<svg\b/, `<svg color="${escapeAttr(c)}"`) : xml;
}

export function SvgXml({xml, width, height, style, color: c, onError, override, ...rest}) {
  if (!xml) return null;
  const flat = StyleSheet.flatten(style) || {};
  // without a size, the document's own (in points), as react-native-svg does
  const own = k => { const m = xml.match(new RegExp(`<svg\\b[^>]*\\s${k}="([\\d.]+)(px)?"`)); return m ? +m[1] : undefined; };
  const w = size(width ?? flat.width ?? own('width') ?? '100%'), h = size(height ?? flat.height ?? own('height') ?? '100%');
  return <SvgView style={[{width: w, height: h}, style]} xml={withColor(xml, c)} {...rest} />;
}
export const SvgCss = SvgXml;
export const SvgWithCss = SvgXml;
export const SvgFromXml = SvgXml;

export async function fetchText(uri) {
  const res = await fetch(uri);
  if (!res.ok && res.status !== 0) throw new Error(`Fetching ${uri} failed with status ${res.status}`);
  return res.text();
}

export function SvgUri({uri, onError, onLoad, fallback, ...rest}) {
  const [xml, setXml] = useState(null);
  const [failed, setFailed] = useState(false);
  useEffect(() => {
    let live = true;
    setFailed(false);
    if (!uri) { setXml(null); return; }
    fetchText(uri).then(t => { if (live) { setXml(t); onLoad?.(); } },
      e => { if (live) { setFailed(true); onError ? onError(e) : console.warn(e?.message ?? e); } });
    return () => { live = false; };
  }, [uri]);
  if (failed) return fallback ?? null;
  return xml ? <SvgXml xml={xml} {...rest} /> : null;
}
export const SvgCssUri = SvgUri;
export const SvgWithCssUri = SvgUri;
export const SvgFromUri = SvgUri;

// a require('./icon.svg') asset (without react-native-svg-transformer): fetched from the bundle
export function LocalSvg({asset, ...rest}) {
  const src = typeof asset === 'number' ? RNImage.resolveAssetSource(asset) : asset;
  return src?.uri ? <SvgUri uri={src.uri} {...rest} /> : null;
}
export const WithLocalSvg = LocalSvg;
export const loadLocalRawResource = async () => null;
export const inlineStyles = x => x;

// The XML helpers of react-native-svg, for apps that parse SVG themselves: not provided
export const camelCase = s => s.replace(/[:-]([a-z])/g, (_, c) => c.toUpperCase());
export function parse() { throw new Error('react-native-svg parse() is not available on webOS; use SvgXml'); }
export const SvgAst = () => null;
