# Contributing

Thanks for helping! Bug reports, library support, docs and runtime work are all welcome. For a
large change, open an issue first so we can agree on the approach.

## Repository layout

```
packages/
  react-native-webos/              the platform package (published to npm)
    index.js, index.d.ts           the TV APIs (Video, Luna, TVFocusGuideView, …)
    metro.js                       withWebOS(): the webos platform and library swaps for Metro
    Libraries/**/*.webos.js        webOS variants of React Native's per-platform modules
    compat/                        webOS sides of community libraries (picked by metro.js)
    ReactWebOS/                    the native runtime (C++) → the `rnwebos` binary
      src/platform/                LG SDL window, TV keyboard (Wayland text_model), video plane
      src/render/                  mounting, view tree, GLES2 painter, focus, scrolling, images
      src/text/                    FreeType + HarfBuzz text layout, bidi
      src/components/              TextInput, Video, SVG, Lottie, View (elevation) components
      src/modules/                 TurboModules: Luna, app lifecycle, media, storage, …
    sdk/                           headers and CMake for third-party native modules
  @react-native-webos/cli/         the CLI commands and `init`
  @react-native-webos/template/    the new-app template
apps/                              showcase, hello (feature demos), compat (library suite), player
cmake/                             the webOS toolchain file, glibc 2.12 compatibility header
patches/                           the small patches applied to React Native and Hermes
scripts/                           fetch, build, stage, package, TV and release helpers
third_party/                       vendored headers (fetched sources land here too, ignored)
tools/                             developer tools (video frame grabber)
docs/                              user docs; docs/development/ for runtime work
```

The repo is an npm workspaces monorepo: `npm install` at the root links the packages into the
apps.

## Working on the JS side

Most of the platform is JavaScript (`packages/react-native-webos`), and needs no native build:
the published runtime is enough.

```sh
npm install
cd apps/tests && echo <TV> > .webos-device && npx react-native run-webos
npm test                       # unit tests (from the root)
```

## Building the runtime

Requirements: Linux x86-64, CMake ≥ 3.20, Ninja, Node ≥ 20, Python 3, and the
[webosbrew buildroot toolchain](https://github.com/openlgtv/buildroot-nc4/releases) unpacked in
`~/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot` (or set `$WEBOS_SDK`).

```sh
./scripts/fetch-deps.sh        # React Native 0.88.1, Hermes, boost, folly, glog, fmt, ICU, …
./scripts/build-hermes.sh      # host hermesc + armv7 Hermes
./scripts/codegen.sh           # React Native's C++ codegen
./scripts/build-runtime.sh     # build/runtime-webos (dev) and build/runtime-webos-release
npm install
./scripts/stage-runtime.sh     # the stripped runtimes → packages/react-native-webos/runtime
./scripts/build-modules.sh     # prebuilt native modules (Nitro, MMKV, ThorVG)
```

After a change: `cmake --build build/runtime-webos`, then `./scripts/stage-runtime.sh` (the CLI
packages the staged runtime), then `npx react-native run-webos` in an app.

The runtime must keep running on **every webOS release**: link only what all of them have
(glibc 2.12 symbols, the libraries LG's SDK guarantees), and `dlopen` anything else. The
[architecture doc](docs/architecture.md) explains the constraints.

## Testing

- **On a TV**: `scripts/tv.sh` drives a rooted TV over SSH (install, launch, logs, screenshots,
  remote key presses). Developer builds of the runtime also read remote keys from
  `/tmp/rnwebos-dev/keys` for scripted tests.
- **The library suite**: `apps/tests` ("All libraries") runs every library check by itself and logs
  `COMPAT SUMMARY n/m pass`; launch it with `{"only": "<name>"}` to run one.
- **Every webOS release**: [Beanjar](https://github.com/webosbrew/beanjar) emulates real LG
  firmware from webOS 1 to 26. The matrix scripts and how to run them are in
  [docs/development/testing.md](docs/development/testing.md); results go in
  [docs/compatibility.md](docs/compatibility.md).

Please say in your pull request how you tested the change (TV model and webOS version, or which
VMs).

## Code and commits

- Match the style around you: 2-space indent, lines up to about 110 columns, in C++ and JS.
  Public JS APIs get TypeScript types in `packages/react-native-webos/index.d.ts`.
- Comments say why, not what; a webOS quirk gets a comment naming the release it was seen on.
- Commits are small and self-contained, with a subject line, what changed, and how it was
  verified.
- Don't use code from GPL-licensed projects: the project is MIT, and so are its dependencies.
- Update `docs/limits.md` when you lift a limit, and the user docs when you change behaviour.

## Releasing (maintainers)

See [docs/development/releasing.md](docs/development/releasing.md).
