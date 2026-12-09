// .lottie files (dotLottie, v1 and v2): a zip holding a manifest, one or more Lottie animations and
// their images. Unpacked to the plain Lottie JSON ThorVG reads: the manifest's first animation
// (or the one named), with its images put inline as data: URIs. Deflated entries are inflated with
// the TV's zlib (libz.so.1, on every webOS), loaded when the first .lottie file is opened.
#pragma once
#include <functional>
#include <string>

namespace rnwebos {

// The animation's JSON from a .lottie file's bytes; "" with *error set when it can't be read.
// animationId: the manifest's id to take, or "" for its first (else the first in the zip).
std::string dotLottieToJson(const std::string& zip, const std::string& animationId, std::string* error);

// A Lottie animation's image assets that name a file ("u" folder + "p" name) put inline as data:
// URIs, read through `read` (folder, as "images/" or "", and file name); ones it can't find are
// left out (logged). The JSON unchanged when it has none; "" with *error when it isn't JSON.
// Without `always`, only an animation naming an image folder (a non-empty "u") is looked into.
using ImageReader = std::function<bool(const std::string& dir, const std::string& file, std::string* bytes)>;
std::string inlineLottieImages(const std::string& json, const ImageReader& read, std::string* error,
                               bool always = false);

} // namespace rnwebos
