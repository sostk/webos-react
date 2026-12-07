// {"screen": "controls"}: @react-native-picker/picker and @react-native-community/slider under the
// remote. Each change is logged (CONTROLS ...).
import {Picker} from '@react-native-picker/picker';
import Slider from '@react-native-community/slider';
import React, {useState} from 'react';
import {Pressable, Text, View} from 'react-native';

const log = (...a) => console.log('CONTROLS', ...a);

export default function ControlsScreen() {
  const [lang, setLang] = useState('en');
  const [volume, setVolume] = useState(0.5);
  const label = {color: '#dde', fontSize: 26, marginTop: 30, marginBottom: 10};
  return (
    <View style={{flex: 1, backgroundColor: '#101820', padding: 60, flexDirection: 'row'}}>
      <Pressable hasTVPreferredFocus onFocus={() => log('button focused')}
        style={({focused}) => ({width: 200, height: 70, marginTop: 60, borderRadius: 8, backgroundColor: focused ? '#4fc3f7' : '#234'})}>
        <Text style={{color: '#fff', fontSize: 26, padding: 16}}>Start</Text>
      </Pressable>
      <View style={{width: 700, marginLeft: 60}}>
        <Text style={label}>Language: {lang}</Text>
        <Picker selectedValue={lang} style={{width: 400, height: 70, color: '#ffd166'}}
          onFocus={() => log('picker focused')} onValueChange={(v, i) => { log('picker', v, i); setLang(v); }}>
          <Picker.Item label="English" value="en" />
          <Picker.Item label="Deutsch" value="de" />
          <Picker.Item label="Klingon (off)" value="tlh" enabled={false} />
          <>
            <Picker.Item label="日本語" value="ja" />
          </>
        </Picker>
        <Text style={label}>Controlled, step 0.1: {volume.toFixed(2)}</Text>
        <Slider style={{width: 600, height: 50}} value={volume} step={0.1} minimumTrackTintColor="#06d6a0" thumbTintColor="#06d6a0"
          onFocus={() => log('slider focused')} onSlidingStart={v => log('slider start', v.toFixed(2))}
          onSlidingComplete={v => log('slider complete', v.toFixed(2))} onValueChange={v => { log('slider', v.toFixed(2)); setVolume(v); }} />
        <Text style={label}>Uncontrolled 0-200, inverted</Text>
        <Slider style={{width: 600, height: 50}} value={50} minimumValue={0} maximumValue={200} inverted
          onFocus={() => log('slider2 focused')} onValueChange={v => log('slider2', v)} onSlidingComplete={v => log('slider2 complete', v)} />
        <Text style={label}>Disabled</Text>
        <Slider style={{width: 600, height: 50}} value={0.3} disabled />
      </View>
    </View>
  );
}
