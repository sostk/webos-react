// Open Cinema: a demo video app for react-native-webos. Browse free, openly licensed films and
// public test streams; play them full screen with TV remote controls.
import React, {useCallback, useState} from 'react';
import {View} from 'react-native';
import Browse from './src/Browse';
import Player from './src/Player';

export default function App() {
  // {screen: 'browse', focusId} | {screen: 'play', id, startAt}
  const [route, setRoute] = useState({screen: 'browse'});
  const play = useCallback((id, startAt) => setRoute({screen: 'play', id, startAt}), []);
  const back = useCallback(id => setRoute({screen: 'browse', focusId: id}), []);
  return (
    <View style={{flex: 1, backgroundColor: '#000'}}>
      {route.screen === 'play'
        ? <Player key={`${route.id}:${route.startAt}`} id={route.id} startAt={route.startAt} onExit={back} />
        : <Browse key={route.focusId ?? 'home'} focusId={route.focusId} onPlay={play} />}
    </View>
  );
}
