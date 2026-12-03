// DeviceInfo (Dimensions, PixelRatio, useWindowDimensions): what the app is laid out in. React
// Native's C++ platform module is a placeholder (1280x720, scale 0, so PixelRatio.get() is 0 and
// pixel rounding gives NaN). The surface is 1920x1080 points; scale is the drawable's pixels per
// point (1 on a 1080p window, 0.667 on 720p).
#pragma once

#include <react/coremodules/DeviceInfoModule.h>

namespace rnwebos {

class DeviceInfoModule : public facebook::react::NativeDeviceInfoCxxSpec<DeviceInfoModule> {
 public:
  static constexpr const char* kModuleName = "DeviceInfo";
  DeviceInfoModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, double width, double height, double scale)
      : NativeDeviceInfoCxxSpec(std::move(jsInvoker)), width_(width), height_(height), scale_(scale) {}

  facebook::react::DeviceInfoConstants getConstants(facebook::jsi::Runtime&) {
    facebook::react::DisplayMetrics metrics{width_, height_, scale_, 1.0};
    return facebook::react::DeviceInfoConstants{.Dimensions = {.window = metrics, .screen = metrics}};
  }

 private:
  double width_, height_, scale_;
};

} // namespace rnwebos
