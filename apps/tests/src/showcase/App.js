// Showcase: a small streaming-style app built only from the libraries an app would pick
// (react-navigation, react-query, FlashList, MMKV, react-native-video, linear-gradient), as an
// end-to-end check of React Native on webOS and a soak target (scripts/soak-tv.sh).
import React from 'react';
import {NavigationContainer, DarkTheme} from '@react-navigation/native';
import {createNativeStackNavigator} from '@react-navigation/native-stack';
import {QueryClient, QueryClientProvider} from '@tanstack/react-query';
import Home from './src/screens/Home';
import Details from './src/screens/Details';
import Player from './src/screens/Player';
import Photo from './src/screens/Photo';
import Search from './src/screens/Search';
import {launches} from './src/store';
import {colors} from './src/ui';

const Stack = createNativeStackNavigator();
const queryClient = new QueryClient({defaultOptions: {queries: {retry: 2}}});
const theme = {...DarkTheme, colors: {...DarkTheme.colors, background: colors.bg}};

export default function App({launchParams}) {
  console.log('showcase', 'launch', launches, JSON.stringify(launchParams ?? {}));
  return (
    <QueryClientProvider client={queryClient}>
      <NavigationContainer theme={theme}
        onStateChange={s => console.log('showcase', 'screen', s?.routes[s.index]?.name)}>
        <Stack.Navigator screenOptions={{headerShown: false, contentStyle: {backgroundColor: colors.bg}}}>
          <Stack.Screen name="Home" component={Home} />
          <Stack.Screen name="Details" component={Details} />
          <Stack.Screen name="Player" component={Player} options={{contentStyle: {backgroundColor: 'transparent'}}} />
          <Stack.Screen name="Photo" component={Photo} />
          <Stack.Screen name="Search" component={Search} />
        </Stack.Navigator>
      </NavigationContainer>
    </QueryClientProvider>
  );
}
