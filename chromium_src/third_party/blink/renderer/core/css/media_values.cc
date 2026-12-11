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
//
// This must stay in sync with TopViewportWidth/TopViewportHeight in
// local_dom_window.cc so that device-width/device-height and
// outerWidth/outerHeight farble the same base value.
int FarbleViewportSize(ExecutionContext* context,
                       LocalFrame* frame,
                       double (*calculate_viewport)(LocalFrame*),
                       int (gfx::Size::*outermost_dimension)() const,
                       int (LocalDOMWindow::*outer_chromium_impl)() const,
                       brave::FarbleKey key) {
  int viewport_size;
  if (auto* top_frame = DynamicTo<LocalFrame>(frame->Top())) {
    // Same-process top frame: read its viewport directly.
    viewport_size = static_cast<int>(calculate_viewport(top_frame));
  } else if (const gfx::Size outermost = frame->GetOutermostMainFrameSize();
             !outermost.IsEmpty()) {
    // Cross-site iframe (OOPIF) with the replicated outermost size available.
    viewport_size = absolute_zoom::AdjustInt((outermost.*outermost_dimension)(),
                                             frame->LayoutZoomFactor());
  } else {
    // OOPIF whose outermost size has not been replicated yet: fall back to the
    // unfarbled Chromium outer size, matching local_dom_window.cc.
    viewport_size = (frame->DomWindow()->*outer_chromium_impl)();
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
    return FarbleViewportSize(                                             \
        context, frame, &MediaValues::CalculateViewportWidth,              \
        &gfx::Size::width, &LocalDOMWindow::outerWidth_ChromiumImpl,       \
        brave::FarbleKey::kWindowInnerWidth);                              \
  }                                                                        \
  int MediaValues::CalculateDeviceWidth_ChromiumImpl(__VA_ARGS__)

#define CalculateDeviceHeight(...)                                         \
  CalculateDeviceHeight(__VA_ARGS__, bool early) {                         \
    ExecutionContext* context = frame->DomWindow()->GetExecutionContext(); \
    if (!brave::BlockScreenFingerprinting(context, early)) {               \
      return CalculateDeviceHeight_ChromiumImpl(frame);                    \
    }                                                                      \
    return FarbleViewportSize(                                             \
        context, frame, &MediaValues::CalculateViewportHeight,             \
        &gfx::Size::height, &LocalDOMWindow::outerHeight_ChromiumImpl,     \
        brave::FarbleKey::kWindowInnerHeight);                             \
  }                                                                        \
  int MediaValues::CalculateDeviceHeight_ChromiumImpl(__VA_ARGS__)

#include <third_party/blink/renderer/core/css/media_values.cc>

#undef CalculateDeviceWidth
#undef CalculateDeviceHeight
