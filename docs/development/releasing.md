# Releasing

The three packages are released together, with the same version: `react-native-webos`,
`@react-native-webos/cli` and `@react-native-webos/template`.

1. Build the runtimes and modules from a clean tree (`scripts/build-runtime.sh`,
   `scripts/build-modules.sh`) and test on a TV, and on the webOS matrix for a runtime change
   ([testing](testing.md)); update [compatibility](../compatibility.md).
2. Set the version in the three `package.json` files, the dependencies between them, and the
   template's `react-native-webos` range; add the version's section to `CHANGELOG.md`; commit.
3. `scripts/release.sh` checks it all: versions, a clean tree, the runtimes staged from the
   current build, the tests, the packs (each with its license), and a new app created and
   packaged from the packs. With `TV=<ip>` it also installs and launches that app on a TV.
4. `npm login` (an owner of the `react-native-webos` package and the `@react-native-webos` npm
   organization), then `scripts/release.sh --publish`: publishes template, cli and
   react-native-webos in that order and tags `v<version>`.
5. `git push origin main v<version>`, and create a GitHub release from the tag with the
   changelog's section.
