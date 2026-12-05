// {"screen":"stack"}: react-navigation's native-stack on webOS: headers (default, styled with a
// right button, transparent, none) and push/pop transitions (slide, fade, from the bottom).
import React, {useState} from 'react';
import {Pressable, Text, View} from 'react-native';
import {NavigationContainer, DarkTheme} from '@react-navigation/native';
import {createNativeStackNavigator} from '@react-navigation/native-stack';

const Stack = createNativeStackNavigator();

function Button({label, onPress, preferred}) {
  const [focused, setFocused] = useState(false);
  return (
    <Pressable onPress={onPress} onFocus={() => setFocused(true)} onBlur={() => setFocused(false)} hasTVPreferredFocus={preferred}
      style={{paddingHorizontal: 32, paddingVertical: 16, borderRadius: 12, backgroundColor: focused ? '#ff6a3d' : '#2a3442', marginRight: 24}}>
      <Text style={{color: 'white', fontSize: 28}}>{label}</Text>
    </Pressable>
  );
}

function Page({navigation, route, color, next, extra}) {
  console.log(`STACK show ${route.name}`);
  return (
    <View style={{flex: 1, backgroundColor: color, padding: 48}}>
      <Text style={{color: 'white', fontSize: 40, marginBottom: 32}}>{route.name}: content starts here</Text>
      {extra != null && <Text style={{color: '#ffca28', fontSize: 32, marginBottom: 24}}>{extra}</Text>}
      <View style={{flexDirection: 'row'}}>
        {next && <Button label={`Open ${next}`} preferred onPress={() => navigation.navigate(next)} />}
        {navigation.canGoBack() && <Button label="Back" onPress={() => navigation.goBack()} />}
      </View>
    </View>
  );
}

export default function StackScreen() {
  return (
    <NavigationContainer theme={DarkTheme}>
      <Stack.Navigator>
        <Stack.Screen name="Home" options={{title: 'Native stack, with a title long enough that it has to be cut short before the view on the right of the header bar, which it would otherwise run into and cover', headerRight: () => <Text style={{color: '#4fc3f7', fontSize: 26}}>right view</Text>}}>
          {p => <Page {...p} color="#0b1016" next="Centred" />}
        </Stack.Screen>
        <Stack.Screen name="Centred" options={{headerTitleAlign: 'center', headerTitleStyle: {fontSize: 34}, title: 'A centred title that is also far too long to fit between the views on either side of it, however wide the TV screen happens to be',
          headerLeft: () => <Text style={{color: '#9ccc65', fontSize: 26}}>a wide left view here</Text>,
          headerRight: () => <Text style={{color: '#4fc3f7', fontSize: 26}}>right</Text>}}>
          {p => <Page {...p} color="#101820" next="Search" />}
        </Stack.Screen>
        <Stack.Screen name="Search" options={({navigation}) => ({title: 'Search',
          headerBackIcon: {type: 'image', source: {uri: 'https://picsum.photos/seed/rnwebos-back/48/48'}},
          headerSearchBarOptions: {placeholder: 'Search movies', onChangeText: e => navigation.setParams({q: e.nativeEvent.text}),
            onSearchButtonPress: e => console.log(`STACK search submit ${e.nativeEvent.text}`)}})}>
          {p => <Page {...p} color="#0b1016" next="Styled" extra={`query: ${p.route.params?.q ?? ''}`} />}
        </Stack.Screen>
        <Stack.Screen name="Styled" options={{animation: 'fade', headerStyle: {backgroundColor: '#7c3aed'}, headerTintColor: '#fff', headerTitleStyle: {fontSize: 40, fontWeight: 'bold'}}}>
          {p => <Page {...p} color="#141a24" next="Transparent" />}
        </Stack.Screen>
        <Stack.Screen name="Transparent" options={{animation: 'slide_from_bottom', headerTransparent: true, title: 'Transparent header'}}>
          {p => <Page {...p} color="#1d3b2a" next="NoHeader" />}
        </Stack.Screen>
        <Stack.Screen name="NoHeader" options={{headerShown: false}}>
          {p => <Page {...p} color="#3b1d2a" />}
        </Stack.Screen>
      </Stack.Navigator>
    </NavigationContainer>
  );
}
