#include "JpegDecoder.h"

namespace rnwebos {

bool decodeJpegWithSystemLib(const uint8_t* data, size_t size, const JpegMinSize& minSize, JpegImage& out) {
  switch (jpeg62::decode(data, size, minSize, out)) {
    case jpeg62::Result::Ok: return true;
    case jpeg62::Result::Failed: return false;
    case jpeg62::Result::Unavailable: break;
  }
  switch (jpeg80::decode(data, size, minSize, out)) {
    case jpeg80::Result::Ok: return true;
    case jpeg80::Result::Failed: return false;
    case jpeg80::Result::Unavailable: break;
  }
  out.error = "no system libjpeg";
  return false;
}

} // namespace rnwebos
