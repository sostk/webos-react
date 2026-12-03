/*
 * Focusable views must exist as real host views (never flattened away), so the focus engine can
 * find them, move between them and send focus/blur/click to their event emitters. Same rule as
 * React Native on Android TV.
 */
#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ShadowNodeTraits.h>

namespace facebook::react::HostPlatformViewTraitsInitializer {

inline bool formsStackingContext(const ViewProps &props)
{
  return props.focusable || props.hasTVPreferredFocus || props.tvFocusGuide;
}

inline bool formsView(const ViewProps &props)
{
  return props.focusable || props.hasTVPreferredFocus || props.tvFocusGuide; // a guide is a region on screen
}

inline bool isKeyboardFocusable(const ViewProps &props)
{
  return props.focusable;
}

} // namespace facebook::react::HostPlatformViewTraitsInitializer
