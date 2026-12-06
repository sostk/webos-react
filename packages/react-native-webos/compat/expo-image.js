// expo-image for webOS: React Native's Image (decoded and cached by the runtime) with expo-image's
// props: source (a string, {uri, headers}, an asset, or a list: the first), placeholder (shown
// while loading), contentFit, tintColor, blurRadius, and its load events. transition, cachePolicy,
// priority and recyclingKey are accepted (the runtime's cache decides).
import React, {forwardRef, useState} from 'react';
import {Image as RNImage, ImageBackground as RNImageBackground, StyleSheet, View} from 'react-native';

const FIT = {cover: 'cover', contain: 'contain', fill: 'stretch', none: 'center', 'scale-down': 'contain'};

function sourceOf(source) {
  if (source == null) return null;
  if (Array.isArray(source)) return sourceOf(source[0]);
  if (typeof source === 'string') return {uri: source};
  if (typeof source === 'number') return source;
  if (typeof source === 'object' && (source.uri != null || source.localUri != null))
    return {uri: source.uri ?? source.localUri, headers: source.headers, width: source.width, height: source.height};
  if (typeof source === 'object' && source.blurhash) return null; // (no blurhash decoder)
  return null;
}

function loadEvent(e) {
  const s = e?.nativeEvent?.source ?? {};
  return {cacheType: 'none', source: {url: s.uri ?? '', width: s.width ?? 0, height: s.height ?? 0, mediaType: null}};
}

export const Image = forwardRef(function Image(props, ref) {
  const {source, placeholder, contentFit, resizeMode, placeholderContentFit, tintColor, blurRadius, style, onLoad,
    onLoadStart, onLoadEnd, onError, transition, cachePolicy, priority, recyclingKey, contentPosition, ...rest} = props;
  const [loaded, setLoaded] = useState(false);
  const [shownKey, setShownKey] = useState(null);
  const src = sourceOf(source);
  const key = typeof src === 'number' ? src : src?.uri;
  if (key !== shownKey) { setShownKey(key); setLoaded(false); }
  const ph = placeholder != null && !loaded ? sourceOf(placeholder) : null;
  const image = (
    <RNImage ref={ref} {...rest} source={src ?? undefined} style={ph ? StyleSheet.absoluteFill : style}
      resizeMode={FIT[contentFit] ?? resizeMode ?? 'cover'} tintColor={tintColor} blurRadius={blurRadius}
      onLoadStart={() => onLoadStart?.()}
      onLoad={e => { setLoaded(true); onLoad?.(loadEvent(e)); }}
      onLoadEnd={() => onLoadEnd?.()}
      onError={e => onError?.({error: e?.nativeEvent?.error ?? 'failed to load'})} />
  );
  if (!ph) return image;
  return (
    <View style={[style, styles.clip]}>
      <RNImage source={ph} style={StyleSheet.absoluteFill} resizeMode={FIT[placeholderContentFit] ?? FIT[contentFit] ?? 'cover'} />
      {image}
    </View>
  );
});
Image.prefetch = (urls, options) => Promise.all((Array.isArray(urls) ? urls : [urls]).map(u => RNImage.prefetch(u).catch(() => false)))
  .then(r => r.every(Boolean));
Image.clearMemoryCache = async () => true;
Image.clearDiskCache = async () => true;
Image.getCachePathAsync = async () => null;
Image.loadAsync = async source => ({width: 0, height: 0, mediaType: null, ...((s => (typeof s === 'object' ? s : {}))(sourceOf(source)))});
Image.generateBlurhashAsync = async () => null;

export const ImageBackground = forwardRef(function ImageBackground({source, contentFit, ...rest}, ref) {
  return <RNImageBackground ref={ref} source={sourceOf(source) ?? undefined} resizeMode={FIT[contentFit] ?? 'cover'} {...rest} />;
});
export const useImage = () => null;
export default Image;

const styles = StyleSheet.create({clip: {overflow: 'hidden'}});
