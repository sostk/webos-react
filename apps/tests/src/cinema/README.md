# Open Cinema

A demo video app for react-native-webos: browse free, openly licensed films and public test
streams, and play them full screen with the TV remote.

- Home: the focused title's artwork and details on top; rows of cards below (Continue watching
  first, once something was left part way).
- Player: the controls show on any key and hide after 5 s of playing; Left/Right seek 10 s
  (presses add up), the remote's media keys work at all times, CC picks a subtitle track,
  BACK returns home and remembers the position (AsyncStorage).


## Content

| Title | Source | Licence |
|---|---|---|
| Tears of Steel, Big Buck Bunny, Sintel (and its trailer) | Blender Foundation open movies; streams from Unified Streaming, Mux and download.blender.org | CC BY 3.0 |
| Live Test Channel | Unified Streaming's live demo stream | test stream |
| Bipbop — Advanced | Apple's HLS examples | test stream |

The artwork in `assets/` is frames of the Blender films and the test streams. Subtitles are
the community SRT files on download.blender.org.
