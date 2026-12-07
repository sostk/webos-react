// {"screen":"layout"}: Reanimated layout animations, played by a script (slow, 1.5 s, to be seen
// in screenshots): five cards enter (each a different preset, one a Keyframe); at 3 s the middle
// one leaves (SlideOutDown) and the ones after it close the gap (LinearTransition); at 6 s two more
// enter; at 9 s the row of them leaves with its parent (the cards' exiting still plays).
import React, {useEffect, useState} from 'react';
import {Text, View} from 'react-native';
import Animated, {
  BounceIn, FadeInRight, FadeOut, FadeOutLeft, Keyframe, LinearTransition, SlideInLeft, SlideOutDown, ZoomIn, ZoomOut,
} from 'react-native-reanimated';

const D = 1500;
const log = msg => console.log(`LAYOUT ${msg}`);
const spin = () => new Keyframe({
  0: {opacity: 0, transform: [{rotate: '-90deg'}, {scale: 0.3}]},
  100: {opacity: 1, transform: [{rotate: '0deg'}, {scale: 1}]},
}).duration(D);
// (a builder per card: withCallback sets the builder's callback)
const ENTER = [() => FadeInRight.duration(D), () => SlideInLeft.duration(D), () => ZoomIn.duration(D), () => BounceIn.duration(D), spin];
const EXIT = [() => FadeOutLeft.duration(D), () => ZoomOut.duration(D), () => SlideOutDown.duration(D), () => FadeOut.duration(D), () => ZoomOut.duration(D)];
const COLORS = ['#ef5350', '#ab47bc', '#42a5f5', '#26a69a', '#ffca28', '#8d6e63', '#78909c'];

function Card({id}) {
  return (
    <Animated.View
      entering={ENTER[id % 5]().withCallback(finished => log(`entered ${id} ${finished}`))}
      exiting={EXIT[id % 5]().withCallback(finished => log(`exited ${id} ${finished}`))}
      layout={LinearTransition.duration(D)}
      style={{width: 200, height: 160, borderRadius: 16, backgroundColor: COLORS[id], alignItems: 'center', justifyContent: 'center'}}>
      <Text style={{color: 'white', fontSize: 40, fontWeight: 'bold'}}>{id}</Text>
    </Animated.View>
  );
}

export default function LayoutScreen() {
  const [ids, setIds] = useState([0, 1, 2, 3, 4]);
  const [row, setRow] = useState(true);
  useEffect(() => {
    const t = [
      setTimeout(() => { log('remove 2'); setIds(l => l.filter(i => i !== 2)); }, 3000),
      setTimeout(() => { log('add 5 6'); setIds(l => [...l, 5, 6]); }, 6000),
      setTimeout(() => { log('remove row'); setRow(false); }, 9000),
    ];
    return () => t.forEach(clearTimeout);
  }, []);
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016', padding: 80}}>
      <Text style={{color: 'white', fontSize: 36, marginBottom: 60}}>Reanimated layout animations</Text>
      {row && (
        <View style={{flexDirection: 'row', gap: 30}}>
          {ids.map(id => <Card key={id} id={id} />)}
        </View>
      )}
    </View>
  );
}
