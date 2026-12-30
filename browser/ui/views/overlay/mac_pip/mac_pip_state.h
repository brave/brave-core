// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_STATE_H_
#define BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_STATE_H_

#include <optional>

#include "mac_pip_geometry.h"

namespace mac_pip {

// Bound correction attempts when the window manager asynchronously moves a
// tucked window back onscreen. Repeated corrections must not fight AppKit.
class FrameCorrectionGuard {
 public:
  bool Allow(double now) {
    if (!std::isfinite(now) || now < 0)
      return false;
    if (attempts_ == 0 || now < start_ || now - start_ >= 2) {
      start_ = now;
      attempts_ = 0;
    }
    if (attempts_ >= 2)
      return false;
    ++attempts_;
    return true;
  }

 private:
  int attempts_ = 0;
  double start_ = 0;
};

// State and decisions live here, separate from AppKit. Only the controller
// moves windows. A returned target never asks it to change the video size.
class DockState {
 public:
  bool blocked() const { return forced_ || prompt_ || detached_; }
  bool tucked() const { return edge_.has_value(); }
  std::optional<Edge> edge() const { return edge_; }
  std::optional<Corner> corner() const { return corner_; }

  std::optional<Rect> Drop(Rect before, Rect after, Point mouse,
                           const Screen& screen, bool command) {
    if (blocked() || tucked() || !IsWindowDrag(before, after) ||
        !GoodScreen(screen))
      return std::nullopt;
    if (command) {
      corner_.reset();
      return ClampToWorkArea(after, screen.work);
    }
    auto side = EdgeForDrop(before, after, mouse, screen);
    if (side) {
      auto dest = TuckedFrame(after, screen, *side);
      if (dest) {
        // Restore to the pre-drag position on this display, including
        // Command-placed windows. A cross-display drag must stay local.
        edge_ = *side;
        if (Contains(screen.work, before, kTolerance)) {
          restore_ = ClampToWorkArea(before, screen.work);
        } else {
          corner_ = NearestCorner(after, screen.work);
          restore_ = PlaceAtCorner(after, screen.work, *corner_);
        }
        return dest;
      }
    }
    corner_ = NearestCorner(after, screen.work);
    return PlaceAtCorner(after, screen.work, *corner_);
  }

  // If a usable area goes away while tucked, the captured visible frame
  // is the last resort. Never leave the window parked without its handle.
  std::optional<Rect> Restore(Rect current, const Screen& screen) {
    if (!tucked())
      return std::nullopt;
    edge_.reset();
    Rect visible = restore_;
    if (IsValid(current)) {
      visible.width = current.width;
      visible.height = current.height;
    }
    if (!GoodScreen(screen))
      return visible;
    return corner_ ? PlaceAtCorner(visible, screen.work, *corner_)
                   : ClampToWorkArea(visible, screen.work);
  }

  std::optional<Rect> Reflow(Rect frame, const Screen& screen) {
    if (blocked() || !IsValid(frame) || !GoodScreen(screen))
      return std::nullopt;
    if (tucked()) {
      auto dest = TuckedFrame(frame, screen, *edge_);
      if (dest)
        return dest;
      return Restore(frame, screen);
    }
    return corner_ ? PlaceAtCorner(frame, screen.work, *corner_)
                   : ClampToWorkArea(frame, screen.work);
  }

  // Reclaim the normal bounds synchronously before Chromium records its
  // own pre-tuck location or shows a permission prompt. The two inhibitions
  // are independent. Neither can re-enable a detached controller.
  std::optional<Rect> SetForced(bool enabled, Rect frame, const Screen& screen) {
    forced_ = enabled;
    return enabled ? Restore(frame, screen) : std::nullopt;
  }
  std::optional<Rect> SetPrompt(bool enabled, Rect frame, const Screen& screen) {
    prompt_ = enabled;
    return enabled ? Restore(frame, screen) : std::nullopt;
  }
  std::optional<Rect> Detach(Rect frame, const Screen& screen) {
    detached_ = true;
    return Restore(frame, screen);
  }

 private:
  Rect restore_{};
  std::optional<Corner> corner_;
  std::optional<Edge> edge_;
  bool forced_ = false;
  bool prompt_ = false;
  bool detached_ = false;
};

}  // namespace mac_pip
#endif  // BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_STATE_H_
