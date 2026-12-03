import {AppRegistry, AppState} from 'react-native';
import {addMemoryLevelListener} from 'react-native-webos';
import App from './App';

// memory pressure (checked by squeezing RAM on a VM): the TV's level and RN's memoryWarning
addMemoryLevelListener((level, previous) => console.log(`MEMORY level ${previous} -> ${level}`));
AppState.addEventListener('memoryWarning', () => console.log('MEMORY memoryWarning'));

AppRegistry.registerComponent('App', () => App);
