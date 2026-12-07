# RN Tests

Every test of react-native-webos in one app: a menu of sections (automatic suites, interface, remote
and input, video, system, libraries, Expo), each with its pages. How to run it, and the launch
parameters that open a page: [docs/development/testing.md](../../docs/development/testing.md).

```sh
npx react-native package-webos            # or --release
```

- It is set up as Expo apps are (`registerRootComponent`, `babel-preset-expo`, `app.json`, a `.env` with
  an `EXPO_PUBLIC_*` variable), which the Expo checks need. They and the demos need internet access.
- A new page is an entry in `src/pages.js`; a new library or Expo check gets its page by itself.
- The "native module" check needs `webos/modules/libhello_native.so`, built from
  `packages/react-native-webos/sdk/example` (not in git).
- The films' and artwork's licences: [src/cinema/README.md](src/cinema/README.md).
