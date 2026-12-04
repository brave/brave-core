/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "third_party/blink/renderer/core/css/media_values.h"

#include "brave/third_party/blink/renderer/core/farbling/brave_session_cache.h"
#include "third_party/blink/renderer/core/frame/local_dom_window.h"
#include "third_party/blink/renderer/core/frame/local_frame.h"
#include "third_party/blink/renderer/core/frame/screen.h"
#include "third_party/blink/renderer/core/layout/adjust_for_absolute_zoom.h"

namespace blink {
namespace {

// Shared implementation for the farbled device width/height getters. Uses the
// top frame's viewport size when available, otherwise falls back to the
// outermost main frame size, and farbles the result.
int FarbleViewportSize(ExecutionContext* context,
                       LocalFrame* frame,
                       double (*calculate_viewport)(LocalFrame*),
                       int outermost_layout_px,
                       brave::FarbleKey key) {
  auto* top_frame = DynamicTo<LocalFrame>(frame->Top());
  const int viewport_size =
      top_frame ? static_cast<int>(calculate_viewport(top_frame))
                : AdjustForAbsoluteZoom::AdjustInt(outermost_layout_px,
                                                   frame->LayoutZoomFactor());
  return brave::FarbleInteger(context, key, viewport_size, 0, 8);
}

}  // namespace
}  // namespace blink

#define CalculateDeviceWidth(...)                                          \
  CalculateDeviceWidth(__VA_ARGS__, bool early) {                          \
    ExecutionContext* context = frame->DomWindow()->GetExecutionContext(); \
    if (!brave::BlockScreenFingerprinting(context, early)) {               \
      return CalculateDeviceWidth_ChromiumImpl(frame);                     \
    }                                                                      \
    return FarbleViewportSize(context, frame,                              \
                              &MediaValues::CalculateViewportWidth,        \
                              frame->GetOutermostMainFrameSize().width(),  \
                              brave::FarbleKey::kWindowInnerWidth);        \
  }                                                                        \
  int MediaValues::CalculateDeviceWidth_ChromiumImpl(__VA_ARGS__)

#define CalculateDeviceHeight(...)                                         \
  CalculateDeviceHeight(__VA_ARGS__, bool early) {                         \
    ExecutionContext* context = frame->DomWindow()->GetExecutionContext(); \
    if (!brave::BlockScreenFingerprinting(context, early)) {               \
      return CalculateDeviceHeight_ChromiumImpl(frame);                    \
    }                                                                      \
    return FarbleViewportSize(context, frame,                              \
                              &MediaValues::CalculateViewportHeight,       \
                              frame->GetOutermostMainFrameSize().height(), \
                              brave::FarbleKey::kWindowInnerHeight);       \
  }                                                                        \
  int MediaValues::CalculateDeviceHeight_ChromiumImpl(__VA_ARGS__)

#include <third_party/blink/renderer/core/css/media_values.cc>

#undef CalculateDeviceWidth
#undef CalculateDeviceHeight
