# @react-native-webos/template

[![npm](https://img.shields.io/npm/v/@react-native-webos/template?color=cb3837)](https://www.npmjs.com/package/@react-native-webos/template)
[![MIT license](https://img.shields.io/badge/license-MIT-blue)](https://github.com/sostk/webos-react/blob/main/LICENSE)

The new-app template of [React Native for LG webOS](https://www.npmjs.com/package/react-native-webos-core).

**You don't install this yourself.** Create an app with:

```sh
npx react-native-webos-core init MyTVApp --id com.example.mytvapp
cd MyTVApp && npm install
```

## What you get

```
MyTVApp/
  App.js                    a first screen: two buttons for the remote
  index.js                  registers it
  metro.config.js           withWebOS(...): adds the webos platform
  babel.config.js
  webos/
    appinfo.json            the app's id, title, version, icons and permissions
    icon.png                80×80 launcher icon
    largeIcon.png           130×130 launcher icon
```

| Script | |
|---|---|
| `npm run webos` | Build, install and launch on the TV |
| `npm start`, then `npm run webos:dev` | Live reload from Metro |
| `npm run webos:log` | The app's log |

Next: [connect your TV](https://github.com/sostk/webos-react/blob/main/docs/running-on-a-tv.md#developer-mode), then
[getting started](https://github.com/sostk/webos-react/blob/main/docs/getting-started.md).

MIT licensed. Not affiliated with LG Electronics or Meta.
