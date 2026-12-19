// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_GEOMETRY_H_
#define BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_GEOMETRY_H_

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace mac_pip {

// AppKit screen points, y increasing upwards. A side Dock can make the
// visible work area several points narrower than the physical display.
struct Rect {
  double x, y, width, height;
};
struct Point {
  double x, y;
};
struct Screen {
  Rect bounds;
  Rect work;
  std::vector<Rect> others;  // Physical display frames, excluding this one.
};

enum class Corner { kLowerLeft, kLowerRight, kUpperLeft, kUpperRight };
enum class Edge { kLeft, kRight };
inline constexpr double kMargin = 12;
inline constexpr double kGrip = 32;
inline constexpr double kTolerance = 1.0;

// Reject corrupt/transient display metrics before any clamp, interpolation,
// CGFloat conversion or AppKit call. Also bounds all arithmetic on input.
inline bool IsCoordinate(double v) {
  return std::isfinite(v) && std::abs(v) <= 10000000;
}

inline bool IsValid(Rect r) {
  return IsCoordinate(r.x) && IsCoordinate(r.y) &&
         IsCoordinate(r.width) && IsCoordinate(r.height) &&
         r.width > 0 && r.height > 0 &&
         IsCoordinate(r.x + r.width) && IsCoordinate(r.y + r.height);
}

inline bool Contains(Rect outer, Rect inner, double tolerance = 0) {
  return IsValid(outer) && IsValid(inner) &&
         inner.x >= outer.x - tolerance && inner.y >= outer.y - tolerance &&
         inner.x + inner.width <= outer.x + outer.width + tolerance &&
         inner.y + inner.height <= outer.y + outer.height + tolerance;
}

inline bool GoodScreen(const Screen& s) {
  return Contains(s.bounds, s.work) && s.work.width >= 1 && s.work.height >= 1;
}

inline bool Overlaps(Rect a, Rect b) {
  return a.x < b.x + b.width && b.x < a.x + a.width &&
         a.y < b.y + b.height && b.y < a.y + a.height;
}

inline bool NearlySame(Rect a, Rect b, double tolerance = kTolerance) {
  return IsValid(a) && IsValid(b) && std::abs(a.x - b.x) <= tolerance &&
         std::abs(a.y - b.y) <= tolerance &&
         std::abs(a.width - b.width) <= tolerance &&
         std::abs(a.height - b.height) <= tolerance;
}

inline Corner NearestCorner(Rect frame, Rect work) {
  const bool right = frame.x + frame.width / 2 >= work.x + work.width / 2;
  const bool top = frame.y + frame.height / 2 >= work.y + work.height / 2;
  if (right)
    return top ? Corner::kUpperRight : Corner::kLowerRight;
  return top ? Corner::kUpperLeft : Corner::kLowerLeft;
}

// Never request a change to the media size. If the display is smaller than
// Chromium's minimum, keep the upper-right close control reachable.
inline Rect PlaceAtCorner(Rect frame, Rect work, Corner corner,
                          double margin = kMargin) {
  if (!IsValid(frame) || !IsValid(work) || !std::isfinite(margin))
    return frame;
  const double dx = std::max(0.0, work.width - frame.width);
  const double dy = std::max(0.0, work.height - frame.height);
  const double mx = std::clamp(margin, 0.0, dx / 2);
  const double my = std::clamp(margin, 0.0, dy / 2);
  const bool right = corner == Corner::kLowerRight ||
                     corner == Corner::kUpperRight;
  const bool top = corner == Corner::kUpperLeft ||
                   corner == Corner::kUpperRight;
  frame.x = work.x + (right ? dx - mx : mx) +
            std::min(0.0, work.width - frame.width);
  frame.y = work.y + (top ? dy - my : my) +
            std::min(0.0, work.height - frame.height);
  return frame;
}

inline Rect ClampToWorkArea(Rect frame, Rect work) {
  if (!IsValid(frame) || !IsValid(work))
    return frame;
  const double high_x = work.x + work.width - frame.width;
  const double high_y = work.y + work.height - frame.height;
  frame.x = std::clamp(frame.x, std::min(work.x, high_x), high_x);
  frame.y = std::clamp(frame.y, std::min(work.y, high_y), high_y);
  return frame;
}

inline bool IsWindowDrag(Rect before, Rect after) {
  return IsValid(before) && IsValid(after) &&
         std::abs(before.width - after.width) <= 0.5 &&
         std::abs(before.height - after.height) <= 0.5 &&
         std::hypot(before.x - after.x, before.y - after.y) >= 4;
}

// A real push past the edge or an intentional cursor drop at the outermost
// few points counts. Normal corner drops and vertical drags never suffice.
inline std::optional<Edge> EdgeForDrop(Rect before, Rect after, Point mouse,
                                       const Screen& screen) {
  if (!IsWindowDrag(before, after) || !GoodScreen(screen) ||
      !IsCoordinate(mouse.x) || !IsCoordinate(mouse.y))
    return std::nullopt;
  const Rect b = screen.bounds;
  if (mouse.x < b.x - 1 || mouse.x > b.x + b.width + 1 ||
      mouse.y < b.y - 1 || mouse.y > b.y + b.height + 1)
    return std::nullopt;
  // A stale sample after a fast swipe should at worst dock the video.
  if (mouse.x < after.x - 6 || mouse.x > after.x + after.width + 6 ||
      mouse.y < after.y - 6 || mouse.y > after.y + after.height + 6)
    return std::nullopt;
  const double distance = after.x - before.x;
  const double push = std::clamp(after.width * 0.28, 48.0, 132.0);
  if (distance <= -16 && (after.x <= b.x - push ||
                          (mouse.x <= b.x + 4 && after.x <= b.x + 4)))
    return Edge::kLeft;
  if (distance >= 16 && (after.x + after.width >= b.x + b.width + push ||
                         (mouse.x >= b.x + b.width - 4 &&
                          after.x + after.width >= b.x + b.width - 4)))
    return Edge::kRight;
  return std::nullopt;
}

inline std::optional<Rect> TuckedFrame(Rect frame, const Screen& screen,
                                       Edge edge) {
  if (!GoodScreen(screen) || !IsValid(frame) || frame.width < 3 * kGrip ||
      frame.height < 44 || frame.width > screen.work.width ||
      frame.height > screen.work.height)
    return std::nullopt;
  Rect tucked = ClampToWorkArea(frame, screen.work);
  tucked.x = edge == Edge::kLeft
                 ? screen.work.x + kGrip - frame.width
                 : screen.work.x + screen.work.width - kGrip;
  if (!IsValid(tucked))
    return std::nullopt;
  // In particular: never park a strip on a seam, or let the hidden portion
  // extend onto a neighboring display, even with gaps/offsets between them.
  Rect corridor = tucked;
  const double outside = edge == Edge::kLeft
      ? screen.bounds.x - tucked.x
      : tucked.x + tucked.width - screen.bounds.x - screen.bounds.width;
  if (outside < kGrip)
    return std::nullopt;
  // A clearance allowance covers fractional-point rounding and shadows.
  corridor.x -= 2;
  corridor.y -= 2;
  corridor.width += 4;
  corridor.height += 4;
  for (const auto& neighbor : screen.others) {
    if (!IsValid(neighbor) || Overlaps(corridor, neighbor))
      return std::nullopt;
  }
  return tucked;
}

// Absolute elapsed time avoids a backlog after wake, a busy browser or
// display-rate changes. Move origins only, never interpolate video sizes.
inline Rect Slide(Rect start, Rect goal, double progress) {
  if (!IsValid(start) || !IsValid(goal))
    return start;
  if (!std::isfinite(progress) || progress >= 1)
    return goal;
  if (progress <= 0)
    return start;
  const double u = 1 - progress;
  return {goal.x + (start.x - goal.x) * u * u * u,
          goal.y + (start.y - goal.y) * u * u * u, goal.width, goal.height};
}

}  // namespace mac_pip
#endif  // BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_GEOMETRY_H_
