# vtgrab

Grabs one frame of what the TV shows through LG's `libvtcapture` (webOS 5+): `blended` is the
video plane and the UI combined, `display` the video alone. The screenshot service
(`com.webos.service.capture`) does not include the hardware video plane, so this is the way to
check `<Video>` output without looking at the panel.

```sh
$WEBOS_SDK/bin/arm-webos-linux-gnueabi-gcc -O2 -o vtgrab vtgrab.c -ldl
vtgrab blended /tmp/frame.ppm 960 540
```

`vtCapture_create()` registers on the Luna bus, so the binary needs an LS2 role for its path
(hyperion-webos gets one by being installed as a service). Without one it aborts with
`LSRegisterPubPriv FAILED`. Packaging it as a service of the app is the clean way to provide that;
not done yet.
