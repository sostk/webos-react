# Testing

## On a TV

`scripts/tv.sh` drives a rooted TV over SSH. Put its address in `.tv-host` at the repo's root (or
set `TV=`); the key comes from `$TV_KEY` (default `~/.ssh/lg_webos`).

```sh
scripts/tv.sh install apps/tests/build/webos/org.reactnative.webos.tests_0.1.0_arm.ipk
scripts/tv.sh launch org.reactnative.webos.tests '{"test":"input"}'   # with launch parameters
scripts/tv.sh log org.reactnative.webos.tests                            # /tmp/<appId>.log
scripts/tv.sh shot screen.png                                            # screenshot (UI + video)
scripts/tv.sh remote down down ok back                                   # real remote presses
scripts/tv.sh sh 'cat /proc/meminfo'                                     # any shell command
```

`tv.sh remote` writes key events into the remote's own input device, so they reach system UI too
(the on-screen keyboard). Developer builds of the runtime also read named keys from
`/tmp/rnwebos-dev/keys` (`echo ok > /tmp/rnwebos-dev/keys` on the TV), which reach only the app.

## The test app

`apps/tests` (RN Tests) holds every test: a menu of sections, each with its pages. OK opens a page,
BACK returns to the menu. The pages are listed in `apps/tests/src/pages.js`; a launch parameter opens
one by its id, also while the app runs:

```
{"test": "input"}                          a page
{"test": "libraries", "only": "svg"}       a suite, only the checks whose name contains "svg"
{"test": "expo/audio"}                     one check
{"test": "all"}                            every automatic suite, then their results
```

Other parameters go to the page (`{"test": "play", "video": URL}`; see the comments in its source).

## The library suite

The "All libraries" page (`{"test": "libraries"}`) runs a check for every supported library, and logs one line per
check and a summary:

```
COMPAT react-native-mmkv PASS get -> v · launch #1 · encrypted 1234 · bytes 1,2,3
COMPAT SUMMARY 31/32 pass
```

`react-native-webview` is expected to fail (not supported).

## Every webOS release (Beanjar)

[Beanjar](https://github.com/webosbrew/beanjar) boots real LG firmware in QEMU, from webOS 1 to
webOS 26. With its VMs set up (see Beanjar's docs; the VM names below are ours), the scripts in
`scripts/beanjar/` run inside Beanjar's environment:

```sh
# the test app, packaged with the developer runtime
(cd apps/tests && npx react-native package-webos)
mkdir -p ipks && cp apps/tests/build/webos/*.ipk ipks/

scripts/beanjar/matrix.sh ipks webos1 webos5 webos26     # every test on each VM
scripts/beanjar/only.sh webos2 requestAnimationFrame 3   # one compat check, alone, 3 runs
```

`matrix.sh` boots each VM twice (Beanjar plays one video per boot): the first boot installs the
app and runs its catalogue page (first frame, alive after 45 s) and a video playback; the second
runs the keyboard check, the library suite and the showcase page. Each VM's logs and screenshots go
to `$RESULTS/<vm>/` (default `~/rnall`) and one line per VM to `summary.tsv`:

```
webos5  install=+  catalogue=frame=yes,alive  keyboard=panel-up,alive  compat=31/32 FAIL:webview  showcase=...  video=events=17,playing=yes,alive
```

Run one VM at a time, or a few on a machine with plenty of cores and memory: the VMs emulate the
TV's ARM code, and an overloaded host makes timing checks (`requestAnimationFrame`, gestures,
navigation) time out. Rerun those with `only.sh` before calling them failures.

**Symbols.** Whether the runtimes and modules will load on each firmware, without booting the
apps: `firmware-libs.sh` copies the shared libraries they link out of a VM (they stay on your
machine), and `scripts/check-symbols.py` checks that each library is there and defines every
function they import, at the version they ask for:

```sh
for vm in webos1 webos2 webos26; do scripts/beanjar/firmware-libs.sh $vm ~/fwlibs/$vm; done
python3 scripts/check-symbols.py ~/fwlibs/webos1 packages/react-native-webos/runtime/rnwebos \
  packages/react-native-webos/prebuilt/*/*.so
FIRMWARE_LIBS=~/fwlibs scripts/release.sh   # every firmware, as part of the release checks
```

Functions the runtime looks up itself (`dlsym`, for features newer firmware has) are not in this
check: they are optional by design.

Known Beanjar limits (not ours): one video playback per boot; no video decoding on the webOS 4.5
OLED C9 image; on the webOS 4 SK8000 image `tvservice` sometimes
crashes while booting, and apps then hang on the splash (reboot the VM).
