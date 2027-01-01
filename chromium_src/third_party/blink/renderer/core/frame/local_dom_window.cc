/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "third_party/blink/renderer/core/frame/local_dom_window.h"

#include "brave/third_party/blink/renderer/core/farbling/brave_session_cache.h"
// Include mouse_event.h, pointer_event.h here to avoid re-defining
// tokens named screenX, screenY:
#include "third_party/blink/renderer/core/events/mouse_event.h"
#include "third_party/blink/renderer/core/events/pointer_event.h"
#include "third_party/blink/renderer/core/frame/local_frame.h"
#include "third_party/blink/renderer/core/layout/adjust_for_absolute_zoom.h"

#define outerHeight outerHeight_ChromiumImpl
#define outerWidth outerWidth_ChromiumImpl
#define screenX screenX_ChromiumImpl
#define screenY screenY_ChromiumImpl
#define resizeTo resizeTo_ChromiumImpl
#define moveTo moveTo_ChromiumImpl

#define BRAVE_LOCAL_DOM_WINDOW_CAN_EXECUTE_SCRIPTS                 \
  if (WebContentSettingsClient* settings_client =                  \
          GetFrame()->GetContentSettingsClient()) {                \
    script_enabled = settings_client->AllowScript(script_enabled); \
  }

// This translation unit has a call to `ScriptEnabled` that is not passing a
// URL, and this override is necessary to correct that call.
#define ScriptEnabled() ScriptEnabled(Url())

#include <third_party/blink/renderer/core/frame/local_dom_window.cc>
#undef BRAVE_LOCAL_DOM_WINDOW_CAN_EXECUTE_SCRIPTS
#undef outerHeight
#undef outerWidth
#undef screenX
#undef screenY
#undef resizeTo
#undef moveTo
#undef ScriptEnabled

namespace blink {

using brave::BlockScreenFingerprinting;
using brave::FarbleInteger;
using brave::FarbleKey;

const SecurityOrigin* GetEphemeralStorageOrigin(LocalDOMWindow* window) {
  auto* frame = window->GetFrame();
  if (!frame) {
    return nullptr;
  }

  if (auto* settings_client = frame->GetContentSettingsClient()) {
    return settings_client->GetEphemeralStorageOriginSync().Get();
  }

  return nullptr;
}

namespace {

// Viewport size to spoof as outerWidth/outerHeight. Same-process frames can
// read the local top window; OOPIFs cannot, so they use the outermost main
// frame size replicated via viewport intersection. That size is in layout
// pixels, so convert to CSS pixels the same way innerWidth/innerHeight do.
int CssPixelsFromOutermostLayoutSize(const LocalFrame* frame, int layout_px) {
  return AdjustForAbsoluteZoom::AdjustInt(layout_px, frame->LayoutZoomFactor());
}

int TopViewportWidth(const LocalDOMWindow* window) {
  // Same-process frames can read the local top window directly.
  if (auto* top_window = DynamicTo<LocalDOMWindow>(window->top())) {
    return top_window->innerWidth();
  }

  // Cross-site iframes (OOPIF) flow.
  // window->top() is RemoteDOMWindow, which runs in a different process than
  // the parent frame, whose window size we want to use to produce identical
  // farbling results in both these windows.
  //
  // Upstream provides that information to remote frames only via
  // `GetOutermostMainFrameSize`, when they are created. That allows to use the
  // outermost main frame size replicated from the parent via viewport
  // intersection.  However, it's asynchronously filled in so we may not always
  // have the value available even after the frame's first script runs (for e.g.
  // during cold starts). In that case fall back to the unfarbled Chromium
  // outerWidth.
  if (LocalFrame* frame = window->GetFrame()) {
    const gfx::Size outermost = frame->GetOutermostMainFrameSize();
    if (!outermost.IsEmpty()) {
      return CssPixelsFromOutermostLayoutSize(frame, outermost.width());
    }
    return window->outerWidth_ChromiumImpl();
  }
  return 0;
}

int TopViewportHeight(const LocalDOMWindow* window) {
  if (auto* top_window = DynamicTo<LocalDOMWindow>(window->top())) {
    return top_window->innerHeight();
  }
  // Similar considerations as TopViewportWidth.
  if (LocalFrame* frame = window->GetFrame()) {
    const gfx::Size outermost = frame->GetOutermostMainFrameSize();
    if (!outermost.IsEmpty()) {
      return CssPixelsFromOutermostLayoutSize(frame, outermost.height());
    }
    return window->outerHeight_ChromiumImpl();
  }
  return 0;
}

}  // namespace

int LocalDOMWindow::outerWidth() const {
  // Prevent fingerprinter use of outerWidth by returning a farbled value near
  // innerWidth instead:
  ExecutionContext* context = GetExecutionContext();
  return BlockScreenFingerprinting(context)
             ? FarbleInteger(context, brave::FarbleKey::kWindowInnerWidth,
                             TopViewportWidth(this), 0, 8)
             : outerWidth_ChromiumImpl();
}

int LocalDOMWindow::outerHeight() const {
  // Prevent fingerprinter use of outerHeight by returning a farbled value near
  // innerHeight instead:
  ExecutionContext* context = GetExecutionContext();
  return BlockScreenFingerprinting(context)
             ? FarbleInteger(context, brave::FarbleKey::kWindowInnerHeight,
                             TopViewportHeight(this), 0, 8)
             : outerHeight_ChromiumImpl();
}

int LocalDOMWindow::screenX() const {
  // Prevent fingerprinter use of screenX, screenLeft by returning value near 0:
  ExecutionContext* context = GetExecutionContext();
  return BlockScreenFingerprinting(context)
             ? FarbleInteger(context, brave::FarbleKey::kWindowScreenX, 0, 0, 8)
             : screenX_ChromiumImpl();
}

int LocalDOMWindow::screenY() const {
  // Prevent fingerprinter use of screenY, screenTop by returning value near 0:
  ExecutionContext* context = GetExecutionContext();
  return BlockScreenFingerprinting(context)
             ? FarbleInteger(context, brave::FarbleKey::kWindowScreenY, 0, 0, 8)
             : screenY_ChromiumImpl();
}

void LocalDOMWindow::resizeTo(int width,
                              int height,
                              ExceptionState& exception_state) const {
  ExecutionContext* context = GetExecutionContext();
  if (BlockScreenFingerprinting(context)) {
    resizeTo_ChromiumImpl(width + outerWidth_ChromiumImpl() - outerWidth(),
                          height + outerHeight_ChromiumImpl() - outerHeight(),
                          exception_state);
  } else {
    resizeTo_ChromiumImpl(width, height, exception_state);
  }
}

void LocalDOMWindow::moveTo(int x, int y) const {
  ExecutionContext* context = GetExecutionContext();
  if (BlockScreenFingerprinting(context)) {
    moveTo_ChromiumImpl(x + screenX_ChromiumImpl() - screenX(),
                        y + screenY_ChromiumImpl() - screenY());
  } else {
    moveTo_ChromiumImpl(x, y);
  }
}

}  // namespace blink
