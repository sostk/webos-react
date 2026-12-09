#include "LottieAnimationView.h"
#include <react/renderer/core/propsConversions.h>
namespace facebook::react {
const char LottieAnimationViewComponentName[] = "LottieAnimationView";

inline void fromRawValue(const PropsParserContext& context, const RawValue& value, LottieColorFilterProp& result) {
  if (!value.hasType<std::unordered_map<std::string, RawValue>>()) return;
  auto map = static_cast<std::unordered_map<std::string, RawValue>>(value);
  if (auto it = map.find("keypath"); it != map.end() && it->second.hasType<std::string>())
    result.keypath = static_cast<std::string>(it->second);
  if (auto it = map.find("color"); it != map.end()) fromRawValue(context, it->second, result.color);
}

LottieAnimationViewProps::LottieAnimationViewProps(const PropsParserContext& c, const LottieAnimationViewProps& s,
                                                   const RawProps& r)
    : ViewProps(c, s, r),
      sourceJson(convertRawProp(c, r, "sourceJson", s.sourceJson, std::string())),
      sourceURL(convertRawProp(c, r, "sourceURL", s.sourceURL, std::string())),
      sourceName(convertRawProp(c, r, "sourceName", s.sourceName, std::string())),
      sourceDotLottieURI(convertRawProp(c, r, "sourceDotLottieURI", s.sourceDotLottieURI, std::string())),
      imageAssetsFolder(convertRawProp(c, r, "imageAssetsFolder", s.imageAssetsFolder, std::string())),
      resizeMode(convertRawProp(c, r, "resizeMode", s.resizeMode, std::string("contain"))),
      progress(convertRawProp(c, r, "progress", s.progress, Float(0))),
      speed(convertRawProp(c, r, "speed", s.speed, Float(1))),
      loop(convertRawProp(c, r, "loop", s.loop, true)),
      autoPlay(convertRawProp(c, r, "autoPlay", s.autoPlay, false)),
      colorFilters(convertRawProp(c, r, "colorFilters", s.colorFilters, std::vector<LottieColorFilterProp>{})) {}

void LottieAnimationViewProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                                       const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  static auto defaults = LottieAnimationViewProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceJson);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceURL);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceName);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceDotLottieURI);
    RAW_SET_PROP_SWITCH_CASE_BASIC(imageAssetsFolder);
    RAW_SET_PROP_SWITCH_CASE_BASIC(resizeMode);
    RAW_SET_PROP_SWITCH_CASE_BASIC(progress);
    RAW_SET_PROP_SWITCH_CASE_BASIC(speed);
    RAW_SET_PROP_SWITCH_CASE_BASIC(loop);
    RAW_SET_PROP_SWITCH_CASE_BASIC(autoPlay);
    RAW_SET_PROP_SWITCH_CASE_BASIC(colorFilters);
  }
}
} // namespace facebook::react
