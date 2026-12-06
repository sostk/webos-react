# apps/expo

Expo packages on webOS: an app set up as Expo apps are (`registerRootComponent`, `babel-preset-expo`,
`app.json`, a `.env` with an `EXPO_PUBLIC_*` variable) that checks each package the runtime has a
webOS side for. Each check logs `EXPO <name> PASS|FAIL <detail>`, then `EXPO SUMMARY <pass>/<all> pass`;
the views (icons, gradient, image, blur) are checked on the screenshot.

```sh
npx react-native package-webos            # or --release
```

The `download` check fetches https://example.com/ (the VM or TV needs internet access).
