# vtgrab

Grabs one frame of the TV's video output through LG's `libvtcapture` (webOS 5+), as a PPM. The
screenshot service (`com.webos.service.capture`) leaves the hardware video plane out, so this is
how to check `<Video>` without looking at the panel.

`vtCapture_create()` registers on the Luna bus, so it only works from an executable with an LS2
role. Every app's generated role allows the `com.webos.vt.*` names vtcapture uses, so the tool is
packaged as a small developer app and run from its install path (root shell on a rooted TV):

```sh
SP=$(mktemp -d); mkdir -p $SP/stage
$WEBOS_SDK/bin/arm-webos-linux-gnueabi-gcc -O2 -o $SP/stage/vtgrab tools/vtgrab/vtgrab.c -ldl
cat > $SP/stage/appinfo.json <<'JSON'
{"id": "org.reactnative.webos.vtgrab", "version": "0.1.0", "vendor": "react-native-webos",
 "type": "native", "main": "vtgrab", "title": "vtgrab (dev)", "icon": "icon.png"}
JSON
cp apps/hello/webos/icon.png $SP/stage/
python3 scripts/mkipk.py --app-dir $SP/stage --out $SP
scripts/tv.sh install $SP/org.reactnative.webos.vtgrab_0.1.0_arm.ipk
scripts/tv.sh sh '/media/developer/apps/usr/palm/applications/org.reactnative.webos.vtgrab/vtgrab display /tmp/f.ppm'
```

`display` is the video plane alone; `blended` was the same on webOS 6.5.3 (no UI in it).
