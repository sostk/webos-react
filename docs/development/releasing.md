# Releasing

The three packages are released together, with the same version: `react-native-webos-core`
(`packages/react-native-webos`: npm refuses the name `react-native-webos`, too similar to react-native-web),
`@react-native-webos/cli` and `@react-native-webos/template`.

1. Build the runtimes and modules from a clean tree (`scripts/build-runtime.sh`,
   `scripts/build-modules.sh`) and test on a TV, and on the webOS matrix for a runtime change
   ([testing](testing.md)); update [compatibility](../compatibility.md).
2. Set the version in the three `package.json` files, the dependencies between them, and the
   template's `react-native-webos-core` range; add the version's section to `CHANGELOG.md`; commit.
3. `scripts/release.sh` checks it all: versions, a clean tree, the runtimes staged from the
   current build, the tests, the packs (each with its license), and a new app created and
   packaged from the packs through a local registry. With `TV=<ip>` it also installs and launches
   that app on a TV; with `FIRMWARE_LIBS=<dir>` it checks the binaries' symbols against each
   firmware's libraries ([testing](testing.md#every-webos-release-beanjar)).
4. `scripts/release.sh --tag` runs the same checks, then tags `v<version>` on the pushed `main`
   and pushes the tag. That starts the **Release** workflow (`.github/workflows/release.yml`):
   - **build**: downloads webosbrew's toolchain and builds everything from source on GitHub's
     runner (`scripts/ci-build.sh`: React Native's deps, Hermes, codegen, both runtimes, the
     native modules, the tests), checks the tag against the packages' version, and packs;
   - **publish**: publishes react-native-webos-core, cli and template to npm (with provenance once the
     repository is public), then creates the GitHub release: the version's `CHANGELOG.md`
     section as notes, the three packs attached, 0.x versions marked as pre-releases.

   `gh run watch` follows it. Running the workflow by hand (Actions → Release → Run workflow)
   does the build only, a dry run whose packs are kept as an artifact.

## One-time setup

- **npm token**: on npmjs.com, Access Tokens → Generate New Token → Granular Access Token, with
  read and write access to the `react-native-webos-core` package and the `react-native-webos`
  organization (for the first release, before the package exists: all packages of the account
  and the organization). Store it as the repository secret `NPM_TOKEN` (Settings → Secrets and
  variables → Actions).
- **Approval** (optional): Settings → Environments → `npm` → Required reviewers, so each
  publish waits for a maintainer's approval in the workflow run.

`scripts/github-release.sh` creates a GitHub release by hand (`--dry-run` shows the notes and
files); the workflow uses it too.
