# @react-native-webos/cli

Command-line tools for [React Native for LG webOS](https://github.com/sostk/webos-react): build, package, install and run React
Native apps on LG TVs. Installed with [`react-native-webos-core`](https://www.npmjs.com/package/react-native-webos-core),
which registers these commands with the React Native CLI:

| `npx react-native …` | |
|---|---|
| `run-webos` | Bundle, package an `.ipk`, install and launch on the TV |
| `dev-webos` | Launch with the JS served by Metro (Fast Refresh) |
| `log-webos` | The app's log |
| `bundle-webos` / `package-webos` / `install-webos` | The steps one by one |

And a new app: `npx react-native-webos-core init MyTVApp --id com.example.mytvapp`.

TVs are reached through LG's Developer Mode (`--ares <device>`) or root SSH (`--device <ip>`).
See [Running on a TV](https://github.com/sostk/webos-react/blob/main/docs/running-on-a-tv.md).
