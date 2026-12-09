// {"screen":"lottie"}: lottie-react-native colorFilters. One animation (a "Circle" shape layer with
// a "Body" group: "Fill" and "Outline"; a "Backdrop" solid layer; "Badge A" and "Badge B", two uses
// of one precomp whose "Dot" has a gradient "Grad") under different filters; the last view's
// filters change after 3 s. Then two .lottie files and two animations with image files, playing.
import React, {useEffect, useState} from 'react';
import {Text, View} from 'react-native';
import LottieView from 'lottie-react-native';

const ks = (x, y, ax = 0, ay = 0) => ({o: {a: 0, k: 100}, r: {a: 0, k: 0}, p: {a: 0, k: [x, y, 0]}, a: {a: 0, k: [ax, ay, 0]}, s: {a: 0, k: [100, 100, 100]}});
const tr = {ty: 'tr', p: {a: 0, k: [0, 0]}, a: {a: 0, k: [0, 0]}, s: {a: 0, k: [100, 100]}, r: {a: 0, k: 0}, o: {a: 0, k: 100}, sk: {a: 0, k: 0}, sa: {a: 0, k: 0}, nm: 'Transform'};
const layer = (fields) => ({ddd: 0, sr: 1, ao: 0, ip: 0, op: 60, st: 0, bm: 0, ...fields});
const ANIMATION = {
  v: '5.7.4', fr: 30, ip: 0, op: 60, w: 200, h: 120, nm: 'colorFilters', ddd: 0,
  assets: [{id: 'badge', layers: [layer({ind: 1, ty: 4, nm: 'Dot', ks: ks(20, 20), shapes: [{ty: 'gr', nm: 'G', it: [
    {ty: 'el', d: 1, nm: 'E', s: {a: 0, k: [36, 36]}, p: {a: 0, k: [0, 0]}},
    {ty: 'gf', nm: 'Grad', o: {a: 0, k: 100}, r: 1, t: 1, s: {a: 0, k: [-18, 0]}, e: {a: 0, k: [18, 0]}, g: {p: 2, k: {a: 0, k: [0, 1, 1, 1, 1, 0.1, 0.1, 0.1]}}},
    tr]}]})]}],
  layers: [
    layer({ind: 1, ty: 0, nm: 'Badge A', refId: 'badge', w: 40, h: 40, ks: ks(35, 95, 20, 20)}),
    layer({ind: 2, ty: 0, nm: 'Badge B', refId: 'badge', w: 40, h: 40, ks: ks(165, 95, 20, 20)}),
    layer({ind: 3, ty: 4, nm: 'Circle', ks: ks(100, 50), shapes: [{ty: 'gr', nm: 'Body', it: [
      {ty: 'el', d: 1, nm: 'Ellipse', s: {a: 0, k: [70, 70]}, p: {a: 0, k: [0, 0]}},
      {ty: 'st', nm: 'Outline', c: {a: 0, k: [1, 1, 1, 1]}, o: {a: 0, k: 100}, w: {a: 0, k: 8}, lc: 2, lj: 2},
      {ty: 'fl', nm: 'Fill', c: {a: 0, k: [1, 0.45, 0.1, 1]}, o: {a: 0, k: 100}, r: 1},
      tr]}]}),
    layer({ind: 4, ty: 1, nm: 'Backdrop', sc: '#334455', sw: 200, sh: 120, ks: ks(0, 0)}),
  ],
};

const CASES = [
  ['none', undefined],
  ['Circle -> blue', [{keypath: 'Circle', color: '#2196f3'}]],
  ['Circle.Body.Outline -> red', [{keypath: 'Circle.Body.Outline', color: 'red'}]],
  ['Backdrop -> yellow', [{keypath: 'Backdrop', color: '#ffeb3b'}]],
  ['Badge A -> green (not B)', [{keypath: 'Badge A', color: '#4caf50'}]],
  ['** -> white 50%', [{keypath: '**', color: 'rgba(255,255,255,0.5)'}]],
  ['*.Body.Fill -> purple, nothing', [{keypath: '*.Body.Fill', color: '#9c27b0'}, {keypath: 'Nothing', color: 'red'}]],
];

// .lottie files (zips): v1 (animations/, images/, deflated) and v2 (a/, i/, the image stored)
const DOT = [
  ['.lottie v1 (spinning picture)', require('./assets/spin-v1.lottie')],
  ['.lottie v2 (spinning picture)', require('./assets/spin-v2.lottie')],
];
// image files: an animation in the app (webos/lottie/spin.json, its picture in webos/lottie/images/),
// and one whose picture is in imageAssetsFolder (webos/pictures/, a green one), as on Android
const FILES = [
  ['file + images/ beside it (amber)', {source: 'lottie/spin'}],
  ['imageAssetsFolder (green)', {source: require('./assets/spin-folder.json'), imageAssetsFolder: 'pictures'}],
];

function Case({label, filters}) {
  return (
    <View style={{alignItems: 'center', margin: 12}}>
      <LottieView source={ANIMATION} progress={0} colorFilters={filters} style={{width: 400, height: 240}} />
      <Text style={{color: '#cdd6e0', fontSize: 22, marginTop: 6}}>{label}</Text>
    </View>
  );
}

export default function LottieScreen() {
  const [later, setLater] = useState(undefined);
  useEffect(() => {
    const t = setTimeout(() => {
      console.log('LOTTIE filters changed');
      setLater([{keypath: 'Circle.Body.Fill', color: '#00e5ff'}, {keypath: 'Badge B', color: '#ff4081'}]);
    }, 3000);
    return () => clearTimeout(t);
  }, []);
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016', padding: 30, flexDirection: 'row', flexWrap: 'wrap'}}>
      {CASES.map(([label, filters]) => <Case key={label} label={label} filters={filters} />)}
      <Case label={later ? 'changed: Fill cyan, Badge B pink' : 'changes in 3 s'} filters={later} />
      {[...DOT.map(([label, source]) => [label, {source}]), ...FILES].map(([label, props]) => (
        <View key={label} style={{alignItems: 'center', margin: 12}}>
          <LottieView {...props} autoPlay loop style={{width: 400, height: 240}}
            onAnimationLoaded={() => console.log('LOTTIE loaded', label)}
            onAnimationFailure={e => console.log('LOTTIE failed', label, e)} />
          <Text style={{color: '#cdd6e0', fontSize: 22, marginTop: 6}}>{label}</Text>
        </View>
      ))}
    </View>
  );
}
