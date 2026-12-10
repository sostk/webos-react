// SPDX-License-Identifier: MIT
// A player for a web page's MediaSource: what the page appends to its SourceBuffers, in whole segments
// (an init segment, or a media segment with the times it covers), played on the TV's decoders. The
// runtime gives <WebView> pages MediaSource with it when the app has a library that exports
// rnw_media_source_player() (lib/modules/libdirectplayer.so, from @react-native-webos/direct-player).
//
// Plain C, as WebViewEngine.h. Every function may be called from any thread; destroy() waits for the
// decoder to stop.
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RNW_MSP_ABI 1

typedef struct rnw_msp rnw_msp;  // one media element's MediaSource

enum {
  RNW_MSP_OPENING = 0,
  RNW_MSP_READY = 1,
  RNW_MSP_PLAYING = 2,
  RNW_MSP_PAUSED = 3,
  RNW_MSP_SEEKING = 4,
  RNW_MSP_ENDED = 5,
  RNW_MSP_ERROR = 6,
};

typedef struct {
  int state;
  int buffering;
  double position;    // seconds
  int width, height;  // the picture (0: not known yet)
  char error[256];
} rnw_msp_status;

typedef struct {
  uint32_t abi;  // RNW_MSP_ABI
  // "" if this TV can play with it, else why not
  const char* (*unavailable)(void);
  // A SourceBuffer type it plays ("video/mp4; codecs=\"avc1.640028\""): MediaSource.isTypeSupported()
  int (*supported)(const char* mime);
  // A player showing in exported video window window_id ("" on TVs without them: set_area places it)
  rnw_msp* (*create)(const char* window_id);
  void (*destroy)(rnw_msp* player);
  // The page's SourceBuffers, numbered from 0 as added, and what it appends to them (the bytes are copied)
  int (*add_buffer)(rnw_msp* player, const char* mime);
  void (*append)(rnw_msp* player, int buffer, int init, double start, double end, const uint8_t* bytes, size_t length);
  void (*remove)(rnw_msp* player, int buffer, double start, double end);
  void (*set_duration)(rnw_msp* player, double seconds);
  void (*end_of_stream)(rnw_msp* player, int ended);
  void (*play)(rnw_msp* player);
  void (*pause)(rnw_msp* player);
  void (*seek)(rnw_msp* player, double seconds);
  void (*set_speed)(rnw_msp* player, double rate);
  void (*set_area)(rnw_msp* player, int x, int y, int width, int height);  // the app's 1920x1080
  void (*status)(rnw_msp* player, rnw_msp_status* out);
} rnw_msp_api;

// Exported by the library.
const rnw_msp_api* rnw_media_source_player(void);

#ifdef __cplusplus
}
#endif
