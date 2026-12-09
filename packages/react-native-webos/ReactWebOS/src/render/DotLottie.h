// .lottie files (dotLottie, v1 and v2): a zip holding a manifest, one or more Lottie animations and
// their images. Unpacked to the plain Lottie JSON ThorVG reads: the manifest's first animation
// (or the one named), with its images put inline as data: URIs. Deflated entries are inflated with
// the TV's zlib (libz.so.1, on every webOS), loaded when the first .lottie file is opened.
#pragma once
#include <string>

namespace rnwebos {

// The animation's JSON from a .lottie file's bytes; "" with *error set when it can't be read.
// animationId: the manifest's id to take, or "" for its first (else the first in the zip).
std::string dotLottieToJson(const std::string& zip, const std::string& animationId, std::string* error);

} // namespace rnwebos
