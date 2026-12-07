// {"screen":"shared"}: Reanimated shared element transitions on react-navigation's native-stack: a
// poster in a row flies to the details screen's large one (4 s, to be seen mid-flight), and back
// on BACK. Logs `SHARED <event>`.
import React, {useState} from 'react';
import {Pressable, Text, View} from 'react-native';
import {NavigationContainer, DarkTheme} from '@react-navigation/native';
import {createNativeStackNavigator} from '@react-navigation/native-stack';
import Animated, {SharedTransition} from 'react-native-reanimated';

const Stack = createNativeStackNavigator();
const COLORS = ['#ff6a3d', '#4fc3f7', '#9ccc65'];
const slow = SharedTransition.duration(4000);

function Poster({i, onPress, preferred}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable onPress={onPress} hasTVPreferredFocus={preferred} onFocus={() => setFocused(true)} onBlur={() => setFocused(false)}
      style={{marginRight: 48, borderRadius: 16, borderWidth: 4, borderColor: focused ? 'white' : 'transparent'}}>
      <Animated.View sharedTransitionTag={`poster-${i}`} sharedTransitionStyle={slow}
        style={{width: 200, height: 300, borderRadius: 12, backgroundColor: COLORS[i], justifyContent: 'flex-end', padding: 16}}>
        <Text style={{color: '#0b1016', fontSize: 28, fontWeight: 'bold'}}>Film {i + 1}</Text>
      </Animated.View>
    </Pressable>
  );
}

function Home({navigation}) {
  return (
    <View style={{flex: 1, backgroundColor: '#0b1016', padding: 64}}>
      <Text style={{color: 'white', fontSize: 40, marginBottom: 40}}>Pick a film</Text>
      <View style={{flexDirection: 'row'}}>
        {COLORS.map((c, i) => <Poster key={i} i={i} preferred={i === 1} onPress={() => { console.log(`SHARED open ${i}`); navigation.navigate('Details', {i}); }} />)}
      </View>
    </View>
  );
}

function Details({route, navigation}) {
  const {i} = route.params;
  return (
    <View style={{flex: 1, backgroundColor: '#141a24', padding: 64, flexDirection: 'row'}}>
      <Animated.View sharedTransitionTag={`poster-${i}`} sharedTransitionStyle={slow}
        style={{width: 480, height: 720, borderRadius: 24, backgroundColor: COLORS[i], justifyContent: 'flex-end', padding: 32}}>
        <Text style={{color: '#0b1016', fontSize: 56, fontWeight: 'bold'}}>Film {i + 1}</Text>
      </Animated.View>
      <View style={{marginLeft: 64}}>
        <Text style={{color: 'white', fontSize: 48, marginBottom: 24}}>Film {i + 1}</Text>
        <Pressable hasTVPreferredFocus onPress={() => navigation.goBack()} style={{padding: 16, backgroundColor: '#2a3442', borderRadius: 12}}>
          <Text style={{color: 'white', fontSize: 28}}>Back</Text>
        </Pressable>
      </View>
    </View>
  );
}

export default function SharedScreen() {
  return (
    <NavigationContainer theme={DarkTheme}>
      <Stack.Navigator screenOptions={{headerShown: false}}>
        <Stack.Screen name="Home" component={Home} />
        <Stack.Screen name="Details" component={Details} />
      </Stack.Navigator>
    </NavigationContainer>
  );
}
