# Running on a TV

The CLI reaches a TV in one of two ways: LG's **Developer Mode** (any TV, nothing changed on it) or
**root SSH** on a TV rooted with webosbrew's tools. Either way, a project's TV is named in
`.webos-device` at the project's root, by a command option, or by an environment variable.

| | Developer Mode | Rooted TV |
|---|---|---|
| `.webos-device` | `ares:<device name>` | the TV's IP address |
| Option | `--ares <device name>` | `--device <ip>` |
| Environment | `RNW_ARES_DEVICE` | `RNW_DEVICE` (key: `RNW_SSH_KEY`) |
| Needs | LG's CLI (`@webos-tools/cli`) | root SSH access (webosbrew) |

## Developer Mode

LG's Developer Mode lets any TV run apps you install yourself, for development.

1. **On the TV**: sign in with an [LG Developer](https://webostv.developer.lge.com) account,
   install the **Developer Mode** app from the LG Content Store, open it, and turn on *Dev Mode
   Status* (the TV restarts) and *Key Server*.
2. **On your computer**: install LG's CLI and register the TV:

   ```sh
   npm install -g @webos-tools/cli
   ares-setup-device -a mytv -i "host=<TV-IP>" -i "port=9922" -i "username=prisoner"
   ares-novacom --device mytv --getkey     # enter the passphrase the Developer Mode app shows
   ares-device -i -d mytv                  # check: prints the TV's model and firmware
   ```

3. **In your project**:

   ```sh
   echo ares:mytv > .webos-device
   npm run webos
   ```

A Developer Mode session lasts a limited time (50 hours at most); extend it in the Developer
Mode app before it runs out, or the TV removes the apps you installed.

## A rooted TV

On a TV rooted with [webosbrew](https://www.webosbrew.org)'s tools and SSH enabled, the CLI
installs and launches over root SSH, without LG's tools:

```sh
echo 192.168.1.20 > .webos-device
export RNW_SSH_KEY=~/.ssh/my_tv_key     # if ssh's default keys aren't the TV's
npm run webos
```

A rooted TV also gives the fastest edit loop and full logs, and is what the project's own tests
use.

## Commands

All are `npx react-native <command>` in your project (the template has npm scripts for the common
ones).

| Command | Does |
|---|---|
| `run-webos` | Bundle the JS, package an `.ipk`, install and launch it |
| `dev-webos` | Launch the installed app with its JS from Metro (start Metro first: `npx react-native start --host 0.0.0.0`) |
| `log-webos` | Print the app's log: your `console.*` output and the runtime's |
| `bundle-webos` | Bundle the JS only (Hermes bytecode and assets into `build/webos`) |
| `package-webos` | Bundle, then write `build/webos/<id>_<version>_arm.ipk` |
| `install-webos` | Install the packaged `.ipk` on the TV |

Options: `--release` (production JS and the release runtime: `run-webos`, `bundle-webos`,
`package-webos`), `--device <ip>` / `--ares <name>` (the TV), `--entry <file>` (JS entry, default
`index.js`), `--port <port>` and `--host-ip <ip>` for `dev-webos` (Metro's port, and this
computer's address as the TV sees it, when it can't be guessed).

## Live reload

```sh
npx react-native start --host 0.0.0.0   # Metro, reachable from the TV
npx react-native dev-webos              # the app on the TV loads its JS from Metro
```

Fast Refresh applies your edits on the TV as you save. Errors and warnings show in LogBox on the
TV (BACK minimises it). `run-webos` goes back to the bundle packaged in the app.

The TV only loads JS from a dev server for apps installed in Developer Mode or by a developer on a
rooted TV (`/media/developer`), never for apps installed from the store.

## The app manifest

`webos/appinfo.json` is webOS's manifest. The fields that matter:

| Field | |
|---|---|
| `id` | The app's id, reverse domain, lower case |
| `version` | `x.y.z`; the `.ipk` is named after it |
| `title`, `icon` (80×80), `largeIcon` (130×130), `iconColor` | How the app looks in the launcher |
| `type: "native"`, `main: "rnwebos"`, `nativeLifeCycleInterfaceVersion: 2` | Keep as the template has them |
| `handlesRelaunch: true` | The app gets relaunches (deep links) while running, through `addRelaunchListener` and `Linking` |
| `transparent: true` | Needed for video, which plays under the UI |
| `requiredPermissions` | The Luna services the app may call (`media.play` for video, `database.operation` for AsyncStorage, …) |

Fonts in `webos/fonts/` (or a library's `react-native.config.js` assets) are packaged with the
app and usable by their family name in `fontFamily`.

## Release builds

```sh
npx react-native package-webos --release
```

The release `.ipk` has production JS and a runtime without developer hooks. Test it with
`npx react-native install-webos` and launch it from the TV's launcher, then submit it through
the [LG Seller Lounge](https://seller.lgappstv.com).

## Troubleshooting

- **`ares-*` not found**: install LG's CLI (`npm install -g @webos-tools/cli`).
- **Install fails in Developer Mode**: check the session hasn't expired (Developer Mode app), and
  that `ares-device -i -d <name>` reaches the TV.
- **The app shows an error screen or closes**: `npx react-native log-webos` shows why. A fatal JS
  error in a release build shows an error screen with Restart and Exit; a native crash closes the
  app, and its next start can read the crash with `getPreviousCrash()`.
- **Nothing changes on save**: make sure the app was started with `dev-webos` and that Metro
  listens on `0.0.0.0`; give `--host-ip` if your computer has several addresses.
