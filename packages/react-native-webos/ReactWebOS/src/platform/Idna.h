// Domain names to their ASCII form (UTS #46 ToASCII, "bücher.de" -> "xn--bcher-kva.de") with the TV's
// ICU (platform/IcuBridge.cpp): for the WebView's URL parser, which is built without Unicode tables.
#pragma once
#include <cstddef>

namespace rnwebos {

// The ASCII form of the UTF-8 name in into out (capacity outSize): its length, or -1 if the name is
// not valid or the TV's ICU can't convert it.
int idnaToAscii(const char* in, size_t length, char* out, size_t outSize);

} // namespace rnwebos
