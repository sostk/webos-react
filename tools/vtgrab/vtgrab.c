/*
 * vtgrab: one frame of what the TV shows, from LG's libvtcapture (webOS 5+), as a PPM.
 * The screenshot service misses the hardware video plane; vtcapture's BLENDED_OUTPUT is the
 * video and the UI combined, DISPLAY_OUTPUT the video alone.
 *
 *   vtgrab [blended|display|scaler] [out.ppm] [width height]
 *
 * Calls as in webosbrew/hyperion-webos (unicapture/backends/libvtcapture.cpp); declarations
 * from webosbrew/tv-native-apis (public domain). Developer tool: run as root on a rooted TV.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct { uint32_t *a; int *b; } VT_DRIVER;
typedef struct { int16_t x, y; } VT_LOC;
typedef struct { int16_t w, h; } VT_RES;
typedef struct { int16_t a, b, c, d; } VT_REGION;
typedef struct { int32_t dump; VT_LOC loc; VT_RES reg; int32_t buf_cnt; int32_t frm; } Props;
typedef struct { int32_t stride; VT_REGION planeregion; VT_REGION activeregion; } PlaneInfo;
typedef struct { char *start_addr0; char *start_addr1; int32_t size0; int32_t size1; } BuffInfo;

enum { SCALER_INPUT, SCALER_OUTPUT, DISPLAY_OUTPUT, BLENDED_OUTPUT, OSD_OUTPUT };

#define SYM(name) name = dlsym(h, #name); if (!name) { fprintf(stderr, "missing %s\n", #name); return 1; }

int main(int argc, char **argv) {
  const char *where = argc > 1 ? argv[1] : "blended";
  const char *out = argc > 2 ? argv[2] : "/tmp/vtgrab.ppm";
  int w = argc > 4 ? atoi(argv[3]) : 960, hgt = argc > 4 ? atoi(argv[4]) : 540;
  int dump = !strcmp(where, "display") ? DISPLAY_OUTPUT : !strcmp(where, "scaler") ? SCALER_OUTPUT : BLENDED_OUTPUT;

  void *h = dlopen("libvtcapture.so.1", RTLD_NOW);
  if (!h) { fprintf(stderr, "libvtcapture: %s\n", dlerror()); return 1; }
  VT_DRIVER *(*vtCapture_create)(void);
  int (*vtCapture_init)(VT_DRIVER *, const char *, char *);
  int (*vtCapture_preprocess)(VT_DRIVER *, char *, Props *);
  int (*vtCapture_planeInfo)(VT_DRIVER *, char *, PlaneInfo *);
  int (*vtCapture_process)(VT_DRIVER *, char *);
  int (*vtCapture_currentCaptureBuffInfo)(VT_DRIVER *, BuffInfo *);
  int (*vtCapture_stop)(VT_DRIVER *, char *);
  int (*vtCapture_postprocess)(VT_DRIVER *, char *);
  int (*vtCapture_finalize)(VT_DRIVER *, char *);
  int (*vtCapture_release)(VT_DRIVER *);
  SYM(vtCapture_create) SYM(vtCapture_init) SYM(vtCapture_preprocess) SYM(vtCapture_planeInfo)
  SYM(vtCapture_process) SYM(vtCapture_currentCaptureBuffInfo) SYM(vtCapture_stop)
  SYM(vtCapture_postprocess) SYM(vtCapture_finalize) SYM(vtCapture_release)

  VT_DRIVER *drv = vtCapture_create();
  if (!drv) { fprintf(stderr, "vtCapture_create failed\n"); return 1; }
  char client[128];
  snprintf(client, sizeof client, "00");
  const char *caller = getenv("VTGRAB_CALLER") ? getenv("VTGRAB_CALLER") : "org.reactnative.webos.vtgrab.service";
  int r = vtCapture_init(drv, caller, client);
  if (r != 0) { fprintf(stderr, "vtCapture_init: %d (17 = not ready, 11 = permission)\n", r); return 1; }
  Props p = {dump, {0, 0}, {(int16_t)w, (int16_t)hgt}, 3, 30};
  if ((r = vtCapture_preprocess(drv, client, &p)) != 0) { fprintf(stderr, "preprocess: %d\n", r); goto fin; }
  PlaneInfo pi;
  if ((r = vtCapture_planeInfo(drv, client, &pi)) != 0) { fprintf(stderr, "planeInfo: %d\n", r); goto post; }
  int pw = pi.planeregion.c, ph = pi.planeregion.d, stride = pi.stride;
  fprintf(stderr, "plane %dx%d stride %d (active %d,%d %dx%d)\n", pw, ph, stride, pi.activeregion.a,
          pi.activeregion.b, pi.activeregion.c, pi.activeregion.d);
  if ((r = vtCapture_process(drv, client)) != 0) { fprintf(stderr, "process: %d\n", r); goto post; }

  BuffInfo b = {0};
  for (int i = 0; i < 50; i++) { // wait for a filled buffer
    usleep(40 * 1000);
    if (vtCapture_currentCaptureBuffInfo(drv, &b) == 0 && b.start_addr0) break;
  }
  if (!b.start_addr0) { fprintf(stderr, "no frame\n"); goto stop; }
  usleep(100 * 1000);
  vtCapture_currentCaptureBuffInfo(drv, &b);

  FILE *f = fopen(out, "wb");
  if (!f) { perror(out); goto stop; }
  fprintf(f, "P6\n%d %d\n255\n", pw, ph);
  const uint8_t *Y = (const uint8_t *)b.start_addr0, *UV = (const uint8_t *)b.start_addr1;
  for (int y = 0; y < ph; y++)
    for (int x = 0; x < pw; x++) { // NV12, BT.709 limited range
      int c = Y[y * stride + x] - 16, d = UV[(y / 2) * stride + (x & ~1)] - 128, e = UV[(y / 2) * stride + (x & ~1) + 1] - 128;
      int R = (298 * c + 459 * e + 128) >> 8, G = (298 * c - 55 * d - 136 * e + 128) >> 8, B = (298 * c + 541 * d + 128) >> 8;
      uint8_t px[3] = {(uint8_t)(R < 0 ? 0 : R > 255 ? 255 : R), (uint8_t)(G < 0 ? 0 : G > 255 ? 255 : G),
                       (uint8_t)(B < 0 ? 0 : B > 255 ? 255 : B)};
      fwrite(px, 1, 3, f);
    }
  fclose(f);
  fprintf(stderr, "wrote %s\n", out);
stop:
  vtCapture_stop(drv, client);
post:
  vtCapture_postprocess(drv, client);
fin:
  vtCapture_finalize(drv, client);
  vtCapture_release(drv);
  return 0;
}
