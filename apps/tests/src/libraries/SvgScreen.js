// {"screen": "svg"}: react-native-svg drawn by the runtime (ThorVG), one tile per feature
import React, {useEffect, useState} from 'react';
import {Text as RNText, View} from 'react-native';
import Svg, {
  Circle, ClipPath, Defs, Ellipse, G, Line, LinearGradient, Mask, Path, Pattern, Polygon, Polyline,
  RadialGradient, Rect, Stop, Symbol, Text, TextPath, TSpan, Use, SvgXml, Image,
  Filter, FeGaussianBlur, FeDropShadow, FeOffset, FeMerge, FeMergeNode, FeColorMatrix, FeFlood, FeComposite, FeBlend,
} from 'react-native-svg';

const XML = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor"
  stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><style>.dot{fill:#ff6a3d;stroke:none}</style>
  <path d="M3 9l9-7 9 7v11a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/><polyline points="9 22 9 12 15 12 15 22"/>
  <circle class="dot" cx="12" cy="6.5" r="1.5"/></svg>`;

// an app component inside <Svg>, animated from JS state
function Spinner() {
  const [a, setA] = useState(0);
  useEffect(() => { const id = setInterval(() => setA(x => (x + 30) % 360), 100); return () => clearInterval(id); }, []);
  return <G rotation={a} origin="50, 50"><Path d="M50 15 A35 35 0 0 1 85 50" stroke="#4fc3f7" strokeWidth={8} fill="none" strokeLinecap="round" /></G>;
}

// onPress / onFocus on elements: the D-pad reaches them, the pointer presses their shape
// (logged as 'svg focus <name>' / 'svg press <name>')
function PressTile() {
  const [focused, setFocused] = useState(null);
  const [count, setCount] = useState({circle: 0, rect: 0});
  const props = name => ({
    onPress: () => { console.log('svg press', name); setCount(c => ({...c, [name]: c[name] + 1})); },
    onFocus: () => { console.log('svg focus', name); setFocused(name); },
    onBlur: () => setFocused(f => (f === name ? null : f)),
  });
  return <>
    <Circle cx="30" cy="50" r="20" fill={focused === 'circle' ? '#ffffff' : '#ff6a3d'} aria-label="Orange circle" {...props('circle')} />
    <Rect x="60" y="35" width="30" height="30" rx="4" fill={focused === 'rect' ? '#ffffff' : '#4fc3f7'} accessibilityHint="Adds one" {...props('rect')} />
    <Text x="50" y="92" fontSize="12" fill="#cdd6e0" textAnchor="middle">{`${count.circle} · ${count.rect}`}</Text>
  </>;
}

const tiles = [
  ['press + focus', <PressTile />],
  ['filters', <>
    <Defs>
      <Filter id="blur"><FeGaussianBlur stdDeviation="3" /></Filter>
      <Filter id="drop" x="-30%" y="-30%" width="160%" height="160%"><FeDropShadow dx="4" dy="4" stdDeviation="2" floodColor="#ff6a3d" /></Filter>
      <Filter id="classic" x="-30%" y="-30%" width="160%" height="160%">
        <FeOffset in="SourceAlpha" dx="0" dy="5" result="o" /><FeGaussianBlur in="o" stdDeviation="2" result="b" />
        <FeColorMatrix in="b" type="matrix" values={[0, 0, 0, 0, 0.3, 0, 0, 0, 0, 0.75, 0, 0, 0, 0, 0.97, 0, 0, 0, 0.9, 0]} result="c" />
        <FeMerge><FeMergeNode in="c" /><FeMergeNode in="SourceGraphic" /></FeMerge>
      </Filter>
      <Filter id="figma" x="-40%" y="-40%" width="180%" height="180%">
        <FeFlood floodOpacity="0" result="BackgroundImageFix" />
        <FeColorMatrix in="SourceAlpha" type="matrix" values="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 127 0" result="hardAlpha" />
        <FeOffset dx="-4" dy="4" /><FeGaussianBlur stdDeviation="1" />
        <FeComposite in2="hardAlpha" operator="out" />
        <FeColorMatrix type="matrix" values="0 0 0 0 0.61 0 0 0 0 0.8 0 0 0 0 0.4 0 0 0 1 0" />
        <FeBlend mode="normal" in2="BackgroundImageFix" /><FeBlend mode="normal" in="SourceGraphic" />
      </Filter>
    </Defs>
    <Circle cx="25" cy="25" r="16" fill="#4fc3f7" filter="url(#blur)" />
    <Rect x="58" y="10" width="30" height="30" rx="4" fill="white" filter="url(#drop)" />
    <Polygon points="25,55 31,70 47,70 34,80 39,95 25,86 11,95 16,80 3,70 19,70" fill="#ffca28" filter="url(#classic)" />
    <Circle cx="73" cy="73" r="15" fill="white" filter="url(#figma)" />
  </>],
  ['textPath', <>
    <Defs><Path id="arc" d="M 12 70 A 38 38 0 0 1 88 70" /><Path id="wave" d="M5 88 Q 27 72 50 88 T 95 88" /></Defs>
    <Use href="#arc" stroke="#345" fill="none" />
    <Text fontSize="13" fill="white" textAnchor="middle"><TextPath href="#arc" startOffset="50%">Text on a curve</TextPath></Text>
    <Text fontSize="9" fill="#ff6a3d"><TextPath href="#wave">wavy line of text here</TextPath></Text>
  </>],
  ['shapes', <>
    <Rect x="5" y="5" width="40" height="40" rx="8" fill="#335" stroke="#8af" strokeWidth={3} />
    <Circle cx="75" cy="25" r="20" fill="#ff6a3d" />
    <Ellipse cx="25" cy="75" rx="20" ry="12" fill="rgba(124,58,237,0.7)" />
    <Polygon points="55,95 75,55 95,95" fill="gold" />
    <Line x1="5" y1="50" x2="95" y2="50" stroke="white" strokeDasharray={[6, 4]} />
  </>],
  ['gradients', <>
    <Defs>
      <LinearGradient id="lg" x1="0" y1="0" x2="1" y2="1"><Stop offset="0" stopColor="#ff6a3d" /><Stop offset="1" stopColor="#7c3aed" /></LinearGradient>
      <RadialGradient id="rg" cx="50%" cy="50%" r="50%"><Stop offset="0" stopColor="#fff" /><Stop offset="1" stopColor="#0d47a1" stopOpacity={0.2} /></RadialGradient>
    </Defs>
    <Rect x="5" y="5" width="90" height="40" rx="6" fill="url(#lg)" />
    <Circle cx="50" cy="73" r="24" fill="url(#rg)" />
  </>],
  ['path + stroke', <>
    <Path d="M10 80 Q 30 10 50 50 T 90 30" fill="none" stroke="#4fc3f7" strokeWidth={5} strokeLinecap="round" />
    <Polyline points={[10, 95, 30, 85, 50, 92, 70, 80, 90, 88]} fill="none" stroke="#9ccc65" strokeWidth={3} strokeLinejoin="round" />
  </>],
  ['transforms', <>
    <Rect x="35" y="35" width="30" height="30" fill="#ff6a3d" rotation={45} origin="50, 50" />
    <G x={10} y={10} scale={0.5}><Rect width="40" height="40" fill="#4fc3f7" /></G>
    <Rect x="60" y="70" width="25" height="15" fill="#9ccc65" transform={[{skewX: '20deg'}]} />
  </>],
  ['clip + mask', <>
    <Defs>
      <ClipPath id="clip"><Circle cx="30" cy="50" r="25" /></ClipPath>
      <Mask id="mask"><Rect x="55" y="5" width="40" height="90" fill="white" /><Circle cx="75" cy="50" r="12" fill="black" /></Mask>
    </Defs>
    <Rect x="0" y="0" width="60" height="100" fill="url(#lgc)" clipPath="url(#clip)" />
    <Rect x="5" y="25" width="50" height="50" fill="#7c3aed" clipPath="url(#clip)" />
    <Rect x="55" y="5" width="40" height="90" fill="#ffca28" mask="url(#mask)" />
  </>],
  ['use + symbol + pattern', <>
    <Defs>
      <Symbol id="star" viewBox="0 0 10 10"><Polygon points="5,0 6.2,3.6 10,3.8 7,6.1 8.1,10 5,7.6 1.9,10 3,6.1 0,3.8 3.8,3.6" fill="gold" /></Symbol>
      <Pattern id="dots" width="10" height="10" patternUnits="userSpaceOnUse"><Circle cx="5" cy="5" r="2" fill="#4fc3f7" /></Pattern>
    </Defs>
    <Rect x="5" y="55" width="90" height="40" fill="url(#dots)" />
    <Use href="#star" x="5" y="5" width="40" height="40" />
    <Use href="#star" x="55" y="5" width="40" height="40" />
  </>],
  ['text', <>
    <Text x="50" y="40" fontSize="22" fill="white" textAnchor="middle" fontWeight="bold">SVG</Text>
    <Text x="14" y="75" fontSize="14" fill="#9ccc65">on <TSpan fill="#ff6a3d">webOS</TSpan></Text>
  </>],
  ['bold', <>
    <Text x="50" y="40" fontSize="20" fill="white" textAnchor="middle">Regular</Text>
    <Text x="50" y="75" fontSize="20" fill="white" textAnchor="middle" fontWeight="bold">Bold</Text>
  </>],
  ['anchor + tspan', <>
    <Line x1="50" y1="0" x2="50" y2="100" stroke="#456" />
    <Text x="50" y="30" fontSize="13" fill="white" textAnchor="start">on <TSpan fill="#ff6a3d">webOS</TSpan></Text>
    <Text x="50" y="58" fontSize="13" fill="white" textAnchor="middle">on <TSpan fill="#ff6a3d">webOS</TSpan></Text>
    <Text x="50" y="86" fontSize="13" fill="white" textAnchor="end">on <TSpan fill="#ff6a3d">webOS</TSpan></Text>
  </>],
  ['image (https)', <Image x="10" y="10" width="80" height="80" href={{uri: 'https://picsum.photos/id/237/160/160.jpg'}}
    onLoad={() => console.log('svg image loaded')} onError={e => console.log('svg image error', e.nativeEvent.error)} />],
  ['image (WebP)', <Image x="10" y="10" width="80" height="80" href={{uri: 'https://picsum.photos/id/237/160/160.webp'}}
    onLoad={() => console.log('svg webp loaded')} onError={e => console.log('svg webp error', e.nativeEvent.error)} />],
  ['image (GIF, SVG)', <>
    <Image x="5" y="25" width="44" height="44" href="data:image/gif;base64,R0lGODdhEAAQAIEAAP94AABayAAAAAAAACwAAAAAEAAQAEAIMAABCBxIsGDBAAgTIjQoUKFChhAjSjToMCHEigsnatzI8SDGix8ZYgwAsmLHkwUDAgA7" />
    <Image x="51" y="25" width="44" height="44" href={{uri: 'https://upload.wikimedia.org/wikipedia/commons/0/02/SVG_logo.svg'}}
      onLoad={() => console.log('svg svg loaded')} onError={e => console.log('svg svg error', e.nativeEvent.error)} />
  </>],
  ['currentColor', <G color="#ff6a3d"><Circle cx="50" cy="50" r="35" fill="none" stroke="currentColor" strokeWidth={10} /></G>],
  ['app component, animated', <><Circle cx="50" cy="50" r="35" stroke="#234" strokeWidth={8} fill="none" /><Spinner /></>],
];

export default function SvgScreen() {
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016', padding: 48, flexDirection: 'row', flexWrap: 'wrap', gap: 32}}>
      {tiles.map(([label, content]) => (
        <View key={label} style={{alignItems: 'center'}}>
          <View style={{backgroundColor: '#1a2230', borderRadius: 12}}>
            <Svg width={220} height={220} viewBox="0 0 100 100">{content}</Svg>
          </View>
          <RNText style={{color: '#cdd6e0', fontSize: 22, marginTop: 8}}>{label}</RNText>
        </View>
      ))}
      <View style={{alignItems: 'center'}}>
        <View style={{backgroundColor: '#1a2230', borderRadius: 12, padding: 30}}><SvgXml xml={XML} width={160} height={160} color="#e8eef5" /></View>
        <RNText style={{color: '#cdd6e0', fontSize: 22, marginTop: 8}}>SvgXml + CSS</RNText>
      </View>
      <View style={{alignItems: 'center'}}>
        <View style={{backgroundColor: '#1a2230', borderRadius: 12}}>
          <Svg width={340} height={220} viewBox="0 0 100 100" preserveAspectRatio="xMidYMid meet"><Circle cx="50" cy="50" r="45" fill="#7c3aed" /></Svg>
        </View>
        <RNText style={{color: '#cdd6e0', fontSize: 22, marginTop: 8}}>meet (circle centred)</RNText>
      </View>
    </View>
  );
}
