// One libjpeg ABI; included by JpegDecoder62.cpp / JpegDecoder80.cpp with RNW_JPEG_LIB_VERSION,
// RNW_JPEG_NS and RNW_JPEG_SONAME defined. jpeg_CreateDecompress checks the version and the
// struct size we pass, so a layout mismatch is an error (caught below), not memory corruption.
#include "JpegDecoder.h"
#include <csetjmp>
#include <cstdio>
#include <dlfcn.h>
extern "C" {
#include <jpeglib.h>
}

static_assert(JPEG_LIB_VERSION == RNW_JPEG_LIB_VERSION, "third_party/jpeg/jconfig.h not used: wrong struct layout");

namespace rnwebos::RNW_JPEG_NS {

namespace {

struct Lib {
  jpeg_error_mgr* (*stdError)(jpeg_error_mgr*) = nullptr;
  void (*create)(j_decompress_ptr, int, size_t) = nullptr;
  int (*readHeader)(j_decompress_ptr, boolean) = nullptr;
  boolean (*start)(j_decompress_ptr) = nullptr;
  JDIMENSION (*readScanlines)(j_decompress_ptr, JSAMPARRAY, JDIMENSION) = nullptr;
  boolean (*finish)(j_decompress_ptr) = nullptr;
  void (*destroy)(j_decompress_ptr) = nullptr;
  boolean (*resync)(j_decompress_ptr, int) = nullptr;
  bool ok = false;
};

const Lib& lib() {
  static const Lib l = [] {
    Lib l;
    void* h = dlopen(RNW_JPEG_SONAME, RTLD_NOW | RTLD_LOCAL);
    if (!h) return l;
    auto sym = [h](const char* n) { return dlsym(h, n); };
    l.stdError = reinterpret_cast<decltype(l.stdError)>(sym("jpeg_std_error"));
    l.create = reinterpret_cast<decltype(l.create)>(sym("jpeg_CreateDecompress"));
    l.readHeader = reinterpret_cast<decltype(l.readHeader)>(sym("jpeg_read_header"));
    l.start = reinterpret_cast<decltype(l.start)>(sym("jpeg_start_decompress"));
    l.readScanlines = reinterpret_cast<decltype(l.readScanlines)>(sym("jpeg_read_scanlines"));
    l.finish = reinterpret_cast<decltype(l.finish)>(sym("jpeg_finish_decompress"));
    l.destroy = reinterpret_cast<decltype(l.destroy)>(sym("jpeg_destroy_decompress"));
    l.resync = reinterpret_cast<decltype(l.resync)>(sym("jpeg_resync_to_restart"));
    l.ok = l.stdError && l.create && l.readHeader && l.start && l.readScanlines && l.finish && l.destroy && l.resync;
    std::printf("[image] %s %s\n", RNW_JPEG_SONAME, l.ok ? "available as the JPEG fallback" : "lacks symbols");
    return l;
  }();
  return l;
}

struct ErrorMgr {
  jpeg_error_mgr pub;
  jmp_buf jump;
  char message[JMSG_LENGTH_MAX];
};
void onError(j_common_ptr c) {
  auto* e = reinterpret_cast<ErrorMgr*>(c->err);
  (*c->err->format_message)(c, e->message);
  std::longjmp(e->jump, 1);
}
void onMessage(j_common_ptr) {} // warnings: quiet

// Memory source (jpeg_mem_src is missing from classic libjpeg 6b).
void initSource(j_decompress_ptr) {}
boolean fillInput(j_decompress_ptr c) { // past the end: a fake EOI, as libjpeg's own sources do
  static const JOCTET eoi[2] = {0xFF, JPEG_EOI};
  c->src->next_input_byte = eoi;
  c->src->bytes_in_buffer = 2;
  return TRUE;
}
void skipInput(j_decompress_ptr c, long n) {
  if (n <= 0) return;
  if (size_t(n) > c->src->bytes_in_buffer) { fillInput(c); return; }
  c->src->next_input_byte += n;
  c->src->bytes_in_buffer -= size_t(n);
}
void termSource(j_decompress_ptr) {}

} // namespace

Result decode(const uint8_t* data, size_t size, const JpegMinSize& minSize, JpegImage& out) {
  const Lib& L = lib();
  if (!L.ok) return Result::Unavailable;
  jpeg_decompress_struct cinfo;
  ErrorMgr err;
  jpeg_source_mgr src;
  cinfo.err = L.stdError(&err.pub);
  err.pub.error_exit = onError;
  err.pub.output_message = onMessage;
  err.message[0] = 0;
  if (setjmp(err.jump)) {
    L.destroy(&cinfo);
    out.error = std::string(RNW_JPEG_SONAME ": ") + err.message;
    return Result::Failed;
  }
  L.create(&cinfo, JPEG_LIB_VERSION, sizeof cinfo);
  src.init_source = initSource;
  src.fill_input_buffer = fillInput;
  src.skip_input_data = skipInput;
  src.resync_to_restart = L.resync;
  src.term_source = termSource;
  src.next_input_byte = data;
  src.bytes_in_buffer = size;
  cinfo.src = &src;
  L.readHeader(&cinfo, TRUE);
  out.sourceWidth = int(cinfo.image_width);
  out.sourceHeight = int(cinfo.image_height);
  cinfo.out_color_space = JCS_RGB; // grayscale is expanded; CMYK fails (stb_image handles those)
  int minWidth = out.sourceWidth, minHeight = out.sourceHeight;
  if (minSize) minSize(out.sourceWidth, out.sourceHeight, minWidth, minHeight);
  unsigned denom = 1; // DCT scaling: the cheapest way down, while staying at least min size
  if (minWidth > 0 && minHeight > 0)
    while (denom < 8 && (cinfo.image_width + denom * 2 - 1) / (denom * 2) >= unsigned(minWidth) &&
           (cinfo.image_height + denom * 2 - 1) / (denom * 2) >= unsigned(minHeight))
      denom *= 2;
  cinfo.scale_num = 1;
  cinfo.scale_denom = denom;
  L.start(&cinfo);
  out.width = int(cinfo.output_width);
  out.height = int(cinfo.output_height);
  const int comps = cinfo.output_components;
  out.rgba.assign(size_t(out.width) * out.height * 4, 255);
  std::vector<JSAMPLE> row(size_t(out.width) * comps);
  while (cinfo.output_scanline < cinfo.output_height) {
    JSAMPROW rows[1] = {row.data()};
    const size_t y = cinfo.output_scanline;
    if (L.readScanlines(&cinfo, rows, 1) != 1) break;
    uint8_t* o = &out.rgba[y * out.width * 4];
    for (int x = 0; x < out.width; ++x)
      for (int c = 0; c < 3; ++c) o[x * 4 + c] = row[x * comps + (comps >= 3 ? c : 0)];
  }
  L.finish(&cinfo);
  L.destroy(&cinfo);
  return Result::Ok;
}

} // namespace rnwebos::RNW_JPEG_NS
