# @react-native-webos/cli

[![npm](https://img.shields.io/npm/v/@react-native-webos/cli?color=cb3837)](https://www.npmjs.com/package/@react-native-webos/cli)
[![MIT license](https://img.shields.io/badge/license-MIT-blue)](https://github.com/sostk/webos-react/blob/main/LICENSE)

Build, package, install and run [React Native apps on LG TVs](https://www.npmjs.com/package/react-native-webos-core).

**You don't install this yourself**: it comes with
[`react-native-webos-core`](https://www.npmjs.com/package/react-native-webos-core), which adds these
commands to the React Native CLI. (An Expo app adds it as a dev dependency:
[guide](https://github.com/sostk/webos-react/blob/main/docs/getting-started.md#add-webos-to-an-existing-react-native-app).)

## A new app

```sh
npx react-native-webos-core init MyTVApp --id com.example.mytvapp
```

`--id` is the app's webOS id: reverse domain, lower case.

## Commands

| `npx react-native …` | |
|---|---|
| `run-webos` | Bundle the JS, package an `.ipk`, install and launch it |
| `dev-webos` | Launch the installed app with its JS from Metro (Fast Refresh) |
| `log-webos` | The app's log: `console.*` and the runtime's |
| `bundle-webos` | Only bundle the JS (Hermes bytecode and assets, into `build/webos`) |
| `package-webos` | Bundle, then write `build/webos/<id>_<version>_arm.ipk` |
| `install-webos` | Install the packaged `.ipk` |

| Option | For | |
|---|---|---|
| `--ares <name>` | run, install, dev, log | A TV in Developer Mode, by its `ares-setup-device` name |
| `--device <ip>` | run, install, dev, log | A rooted TV, by its address |
| `--release` | run, bundle, package | Production JS and the release runtime |
| `--entry <file>` | run, bundle | The JS entry (default `index.js`, else `package.json`'s `main`) |
| `--port <port>` | dev | Metro's port (default 8081) |
| `--host-ip <ip>` | dev | This computer's address as the TV sees it |

## Choosing the TV

| | Developer Mode | Rooted TV |
|---|---|---|
| `.webos-device` file | `ares:<device name>` | the TV's IP address |
| Option | `--ares <device name>` | `--device <ip>` |
| Environment | `RNW_ARES_DEVICE` | `RNW_DEVICE` (SSH key: `RNW_SSH_KEY`) |

Developer Mode needs LG's CLI. Register the TV once, with Developer Mode and its Key Server on:

```sh
npm install -g @webos-tools/cli
ares-setup-device -a mytv -i "host=<TV-IP>" -i "port=9922" -i "username=prisoner"
ares-novacom --device mytv --getkey     # asks for the passphrase the Developer Mode app shows
```

## Live reload

```sh
npx react-native start --host 0.0.0.0   # Metro, reachable from the TV
npx react-native dev-webos              # the app loads its JS from Metro
```

## Release

```sh
npx react-native package-webos --release
```

[Running on a TV](https://github.com/sostk/webos-react/blob/main/docs/running-on-a-tv.md) has the app manifest, publishing and troubleshooting.

MIT licensed. Not affiliated with LG Electronics or Meta.
