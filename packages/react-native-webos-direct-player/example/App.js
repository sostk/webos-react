// Launch parameters: {"uri": "...", "start": seconds}. OK pauses, left and right skip 10 s,
// up and down change the subtitles and the sound, red the speed.
import React, {useRef, useState} from 'react';
import {StyleSheet, Text, View} from 'react-native';
import {useTVEventHandler} from 'react-native-webos-core';
import DirectVideo from '@react-native-webos/direct-player';

const CLIP = 'file:///media/developer/apps/usr/palm/applications/org.reactnative.directplayer/clip.mkv';

export default function App({launchParams}) {
  const video = useRef(null);
  const time = useRef(0);
  const [text, setText] = useState(0); // up: the next subtitles
  const [audio, setAudio] = useState(0); // down: the other audio track
  const [paused, setPaused] = useState(false);
  const [rate, setRate] = useState(launchParams?.rate ?? 1); // red: faster
  const [line, setLine] = useState('Loading');
  const [shown, setShown] = useState('');
  const log = (...a) => console.log('direct-test', ...a);
  useTVEventHandler(e => {
    if (e.eventKeyAction === 1) return;
    if (e.eventType === 'select') setPaused(p => !p);
    if (e.eventType === 'red') setRate(r => (r === 1 ? 1.5 : r === 1.5 ? 2 : 1));
    if (e.eventType === 'up') setText(x => x + 1);
    if (e.eventType === 'down') setAudio(x => 1 - x);
    if (e.eventType === 'right') video.current?.seek(time.current + 10);
    if (e.eventType === 'left') video.current?.seek(Math.max(0, time.current - 10));
  });
  return (
    <View style={StyleSheet.absoluteFill}>
      <DirectVideo ref={video} style={StyleSheet.absoluteFill} paused={paused}
        source={{uri: launchParams?.uri ?? CLIP, startPosition: (launchParams?.start ?? 0) * 1000}}
        rate={rate} losslessStereo={!!launchParams?.lossless} selectedAudioTrack={{type: 'index', value: audio}} selectedTextTrack={{type: 'index', value: text}}
        onLoad={e => { log('load', JSON.stringify(e)); setLine(''); }}
        onProgress={e => { time.current = e.currentTime; setShown(e.currentTime.toFixed(1)); if (Math.floor(e.currentTime * 4) % 8 === 0) log('time', e.currentTime, Date.now()); }}
        onBuffer={e => log('buffer', e.isBuffering)} onSeek={e => log('seek', e.seekTime)} onEnd={() => { log('end'); setLine('Ended'); }}
        onError={e => { log('error', JSON.stringify(e)); setLine(e.error.errorText); }} />
      <Text style={{position: 'absolute', left: 60, top: 40, color: '#fff', fontSize: 36}}>{line} {shown} {paused ? 'paused' : ''}</Text>
    </View>
  );
}
