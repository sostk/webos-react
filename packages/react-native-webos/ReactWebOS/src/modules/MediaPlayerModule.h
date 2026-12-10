// WebOSMediaPlayer: video through LG's NDL media library (libNDL_media.so.1), the way LG's
// flutter-webos video_player plugin plays it: one NDL player slot per <Video>, initialised with
// the exported video window, loading a URI with {"option":{"appId","windowId"}}.
//
//   create(windowId) -> slot (-1: unavailable)    load(slot, uri, payloadJson) -> bool
//   play(slot) / pause(slot) / seek(slot, ms) / unload(slot) / release(slot)
//   selectTrack(slot, "audio" | "subtitle", index) -> bool   setSubtitleEnable(slot, on) -> bool
//   events: DeviceEventEmitter 'webosMediaEvent' {slot, event}  (NDL's JSON event objects)
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include <string>

namespace rnwebos {

// Places an NDL player's picture (UI pixels) with NDL_MediaSetDisplayWindow, on TVs without
// exported video windows (webOS 4). Elsewhere NDL plays into our exported window (webOS 26:
// NDL_MediaInitWithWindowId; webOS 5-25: NDL asks SDL for it and the interposers in
// platform/VideoPlane.cpp answer) and the renderer places that window.
void ndlPlaceVideo(int slot, int x, int y, int w, int h);

// Unloads every player in use: when the app closes, before SDL goes (media first).
void releaseAllMedia();

// The same players from native code (WebView pages' <video> and <audio>), sharing the slots with JS's.
namespace NativeMedia {
// A player for windowId ("" for sound alone), whose events (NDL's JSON) go to onEvent, on NDL's
// thread, instead of to JS; -1 if none is free. A load replaces what the slot had.
int create(const std::string& windowId, std::function<void(const char* json)> onEvent);
bool load(int slot, const std::string& uri, const std::string& payload);
bool play(int slot);
bool pause(int slot);
bool seek(int slot, long long ms);
bool unload(int slot);  // false while it is still loading (NDL refuses): release once it has loaded
void release(int slot); // frees the slot; no event comes after it returns
} // namespace NativeMedia

class MediaPlayerModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSMediaPlayer";
  using EmitEvent = std::function<void(int slot, std::string eventJson)>;
  MediaPlayerModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, EmitEvent emit);
};

} // namespace rnwebos
