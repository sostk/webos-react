// lottie-react-native's colorFilters on webOS: applied to the animation's JSON before ThorVG loads
// it (ThorVG overrides only "slots" an animation names). As lottie-react-native on Android: each
// filter's keypath with ".**" appended, matched against layer and content names ("nm"; "*" any one
// name, "**" any run of them), through shape groups and precomps; what matches takes the colour
// as Android's SimpleColorFilter (Porter-Duff SRC_ATOP) draws it: fills, strokes, gradient stops
// and solid layers get its RGB, their alpha multiplied by its alpha. A precomp reached through a
// match is copied first, so the other layers that use it keep their colours.
#pragma once
#include <string>
#include <vector>

namespace rnwebos {

struct LottieColorFilter {
  std::string keypath;
  float r = 0, g = 0, b = 0, a = 1; // 0..1
};

// The animation with the filters applied; the JSON as given if none match (or it doesn't parse).
std::string applyLottieColorFilters(const std::string& json, const std::vector<LottieColorFilter>& filters);

} // namespace rnwebos
