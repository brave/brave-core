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

// Farbled device width/height near the top frame's viewport, so a cross-site
// iframe spoofs the same value as the top frame. Same-process frames read the
// local top frame. For a cross-site iframe (OOPIF) frame->Top() is remote, so
// use the outermost main frame size the parent replicates via viewport
// intersection (in layout pixels), falling back to this frame's own viewport
// until that value arrives.
int FarbleViewportSize(ExecutionContext* context,
                       LocalFrame* frame,
                       double (*calculate_viewport)(LocalFrame*),
                       int outermost_layout_px,
                       brave::FarbleKey key) {
  int viewport_size;
  if (auto* top_frame = DynamicTo<LocalFrame>(frame->Top())) {
    viewport_size = static_cast<int>(calculate_viewport(top_frame));
  } else if (outermost_layout_px == 0) {
    viewport_size = static_cast<int>(calculate_viewport(frame));
  } else {
    viewport_size = AdjustForAbsoluteZoom::AdjustInt(outermost_layout_px,
                                                     frame->LayoutZoomFactor());
  }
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
