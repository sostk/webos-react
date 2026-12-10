// react-native-udp for webOS: its createSocket ({type: 'udp4'}), from the runtime's dgram (Node's
// dgram API, as react-native-udp's own). Swapped in for 'react-native-udp' by react-native-webos/metro.
import dgram from '../dgram';

export default dgram;
export const {createSocket} = dgram;
