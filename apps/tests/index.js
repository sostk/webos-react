import {registerRootComponent} from 'expo';
import {AppState, LogBox} from 'react-native';
import {addMemoryLevelListener} from 'react-native-webos-core';
import App from './App';

// memory pressure (checked by squeezing RAM on a VM): the TV's level and RN's memoryWarning
addMemoryLevelListener((level, previous) => console.log(`MEMORY level ${previous} -> ${level}`));
AppState.addEventListener('memoryWarning', () => console.log('MEMORY memoryWarning'));

// a development warning's popup would take the remote's focus and BACK from the page (still logged)
LogBox.ignoreAllLogs();

registerRootComponent(App);
