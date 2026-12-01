# react-native-webos

JavaScript APIs for React Native apps running on the native LG webOS runtime.

```js
import {Luna, useLunaSubscription, isWebOS, webOSVersion} from 'react-native-webos';

const info = await Luna.call('luna://com.webos.service.tv.systemproperty/getSystemInfo', {keys: ['modelName']});
const net = useLunaSubscription('luna://com.webos.service.connectionmanager/getStatus', {});
```

Which services an app may call is decided by the role file webOS generates for it at install time.
