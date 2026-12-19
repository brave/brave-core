// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Portable tests for the production edge, motion and lifecycle decisions.
// This binary deliberately does not require AppKit or use mock browser code.
#include "mac_pip_state.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <random>

namespace {
using namespace mac_pip;

constexpr std::uint32_t kSeed = 0x50495032;
constexpr int kLayouts = 25000;
constexpr int kSessions = 1000;
constexpr int kEvents = 200;
const Screen kScreen{{0, 0, 1440, 900}, {0, 48, 1440, 828}, {}};
constexpr Rect kStart{510, 342, 320, 180};
constexpr Rect kLeft{-120, 212, 320, 180};
constexpr Rect kRight{1240, 100, 320, 180};
constexpr Point kLeftMouse{30, 302};
constexpr Point kRightMouse{1410, 190};
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

const char* phase = "deterministic";
int trial = -1;
int step = -1;
std::uint64_t checks = 0;

// Always exercise checks, including when compiled with -DNDEBUG.
void Check(bool ok, const char* condition, int line) {
  ++checks;
  if (ok)
    return;
  std::cerr << "state_test.cc:" << line << ": " << condition << " failed"
            << " (phase=" << phase << ", seed=" << kSeed << ", trial="
            << trial << ", step=" << step << ")\n";
  std::exit(1);
}
#define CHECK(expr) Check(static_cast<bool>(expr), #expr, __LINE__)

void Same(Rect actual, Rect expected) {
  CHECK(std::abs(actual.x - expected.x) < 1e-7);
  CHECK(std::abs(actual.y - expected.y) < 1e-7);
  CHECK(actual.width == expected.width);
  CHECK(actual.height == expected.height);
}

Rect Target(std::optional<Rect> r) {
  CHECK(r.has_value());
  CHECK(IsValid(*r));
  return *r;
}

// Independent checks on the visible rectangle, with fractional-point leeway.
void Visible(Rect r, Rect work) {
  CHECK(r.x >= work.x - 1e-7);
  CHECK(r.y >= work.y - 1e-7);
  CHECK(r.x + r.width <= work.x + work.width + 1e-7);
  CHECK(r.y + r.height <= work.y + work.height + 1e-7);
}

void Parked(Rect r, Rect work, Edge side) {
  const double overlap = std::min(r.x + r.width, work.x + work.width) -
                         std::max(r.x, work.x);
  CHECK(std::abs(overlap - kGrip) < 1e-7);
  CHECK(side == Edge::kLeft ? r.x < work.x
                            : r.x + r.width > work.x + work.width);
  CHECK(r.y >= work.y - 1e-7);
  CHECK(r.y + r.height <= work.y + work.height + 1e-7);
}

Rect TuckLeft(DockState& state) {
  const Rect parked = Target(state.Drop(kStart, kLeft, kLeftMouse, kScreen, false));
  CHECK(state.tucked() && state.edge() == Edge::kLeft && !state.blocked());
  Same(parked, {-288, 212, 320, 180});
  return parked;
}

void Gestures() {
  DockState s;
  CHECK(!s.tucked() && !s.corner() && !s.blocked());
  for (auto after : {kStart, Rect{511, 343, 320, 180},
                     Rect{550, 400, 321, 180}, Rect{-100, 200, 320, 181}}) {
    CHECK(!s.Drop(kStart, after, kLeftMouse, kScreen, false));
    CHECK(!s.tucked() && !s.corner());
  }

  // A release near an edge is distinct from pushing the window through it.
  CHECK(!EdgeForDrop(kStart, {10, 60, 320, 180}, {12, 80}, kScreen));
  CHECK(!EdgeForDrop(kStart, {-40, 60, 320, 180}, {20, 80}, kScreen));
  CHECK(!EdgeForDrop({0, 400, 320, 180}, {0, 60, 320, 180}, {2, 80}, kScreen));
  CHECK(!EdgeForDrop({12, 60, 320, 180}, {0, 60, 320, 180}, {1, 80}, kScreen));
  CHECK(!EdgeForDrop(kStart, kLeft, {-101, 310}, kScreen));
  CHECK(!EdgeForDrop(kStart, kRight, {1570, 235}, kScreen));
  CHECK(!EdgeForDrop(kStart, kRight, {300, 235}, kScreen));
  CHECK(!EdgeForDrop(kStart, kLeft, {4, 840}, kScreen));
  CHECK(EdgeForDrop(kStart, {0, 60, 320, 180}, {2, 80}, kScreen) == Edge::kLeft);
  CHECK(EdgeForDrop(kStart, {1120, 60, 320, 180}, {1439, 80}, kScreen) == Edge::kRight);
  CHECK(EdgeForDrop(kStart, kLeft, kLeftMouse, kScreen) == Edge::kLeft);
  CHECK(EdgeForDrop(kStart, kRight, kRightMouse, kScreen) == Edge::kRight);

  // Ensure command placement clears the corner and suppresses edge parking.
  Same(Target(s.Drop(kStart, {1000, 620, 320, 180}, {1100, 740}, kScreen,
                     false)), {1108, 684, 320, 180});
  CHECK(s.corner() == Corner::kUpperRight);
  Same(Target(s.Reflow({130, 300, 280, 340}, kScreen)), {1148, 524, 280, 340});
  Same(Target(s.Drop(kStart, kRight, kRightMouse, kScreen, true)),
       {1120, 100, 320, 180});
  CHECK(!s.tucked() && !s.corner());
  Same(Target(s.Drop(kStart, {360, 100, 320, 180}, {500, 170}, kScreen,
                     true)), {360, 100, 320, 180});
  const Rect parked = Target(s.Drop({360, 100, 320, 180}, kRight, kRightMouse,
                                    kScreen, false));
  CHECK(s.edge() == Edge::kRight);
  Same(parked, {1408, 100, 320, 180});
  CHECK(!s.Drop(parked, kLeft, kLeftMouse, kScreen, false));
  Same(Target(s.Restore(parked, kScreen)), {360, 100, 320, 180});
  CHECK(!s.Restore(parked, kScreen) && !s.tucked());

  // A previously anchored corner stays anchored as natural video size changes.
  const Rect corner = Target(s.Drop(kStart, {30, 60, 320, 180}, {70, 100},
                                    kScreen, false));
  Same(corner, {12, 60, 320, 180});
  CHECK(s.corner() == Corner::kLowerLeft);
  Target(s.Drop(corner, kRight, kRightMouse, kScreen, false));
  const Rect portrait = Target(s.Reflow({1408, 320, 190, 640}, kScreen));
  Same(portrait, {1408, 236, 190, 640});
  Same(Target(s.Restore(portrait, kScreen)), {12, 60, 190, 640});
}

void Displays() {
  const Screen left{{-1920, -420, 1920, 1080}, {-1840, -420, 1840, 1056},
                    {kScreen.bounds}};
  DockState s;
  // Cross-display drags onto an exposed edge restore on the new display.
  const Rect far = Target(s.Drop(kStart, {-2080, 380, 320, 180}, {-1900, 440},
                                 left, false));
  Same(far, {-2128, 380, 320, 180});
  CHECK(s.corner() == Corner::kUpperLeft);
  Same(Target(s.Restore(far, left)), {-1828, 444, 320, 180});

  // Same side, different work areas (side Dock hidden vs visible).
  Screen changed = left;
  changed.work.x = -1920;
  changed.work.width = 1920;
  Target(s.Drop({-1828, 444, 320, 180}, {-2080, 380, 320, 180},
                {-1900, 440}, left, false));
  Same(Target(s.Reflow(far, changed)), {-2208, 380, 320, 180});
  Same(Target(s.Reflow(far, kScreen)), {-288, 380, 320, 180});
  Same(Target(s.Restore({-288, 380, 320, 180}, kScreen)), {12, 684, 320, 180});

  // A neighbor can be separated by a gap or only overlap part of the video.
  for (const auto& neighbor : {Rect{-1920, 0, 1920, 1080},
                               Rect{-1920, 391, 1830, 900},
                               Rect{-1920, 393, 1920, 900}, kScreen.bounds}) {
    Screen seam = kScreen;
    seam.others.push_back(neighbor);
    DockState seam_state;
    CHECK(!TuckedFrame(kLeft, seam, Edge::kLeft));
    const auto snapped = Target(seam_state.Drop(kStart, kLeft, kLeftMouse,
                                               seam, false));
    Same(snapped, {12, 60, 320, 180});
    CHECK(!seam_state.tucked());
    DockState hotplug;
    const Rect parked = TuckLeft(hotplug);
    Same(Target(hotplug.Reflow(parked, seam)), kStart);
    CHECK(!hotplug.tucked());
  }

  Screen offset = kScreen;
  offset.others.push_back({-1280, 440, 1280, 720});
  CHECK(TuckedFrame(kLeft, offset, Edge::kLeft));
  CHECK(!TuckedFrame({-120, 460, 320, 180}, offset, Edge::kLeft));
  CHECK(TuckedFrame({-120, 460, 320, 180}, offset, Edge::kRight));
  // Shrinking a display below PiP size must restore the upper controls.
  DockState shrunk;
  const Rect tucked = TuckLeft(shrunk);
  const Screen tiny{{100, 50, 170, 130}, {100, 50, 170, 100}, {}};
  Same(Target(shrunk.Reflow(tucked, tiny)), {100, -30, 320, 180});
  CHECK(!shrunk.tucked());
  CHECK(!TuckedFrame({0, 0, 80, 50}, kScreen, Edge::kRight));
  CHECK(!TuckedFrame({0, 0, 196, 42}, kScreen, Edge::kLeft));
  const Screen wide_dock{{0, 0, 900, 600}, {180, 0, 720, 600}, {}};
  CHECK(!TuckedFrame({0, 0, 200, 140}, wide_dock, Edge::kLeft));
}

void Handoff() {
  for (const bool first_forced : {false, true}) {
    for (const bool remove_forced_first : {false, true}) {
      DockState s;
      const Rect tucked = TuckLeft(s);
      auto notify = [&](bool forced, bool active, Rect current) {
        return forced ? s.SetForced(active, current, kScreen)
                      : s.SetPrompt(active, current, kScreen);
      };
      // Includes interruption while the native animation is still in flight.
      const Rect partial = Slide(kLeft, tucked, 0.25);
      Same(Target(notify(first_forced, true, partial)), kStart);
      CHECK(s.blocked() && !s.tucked());
      CHECK(!notify(first_forced, true, kStart));  // duplicate notification
      CHECK(!notify(!first_forced, true, kStart));
      CHECK(!notify(remove_forced_first, false, kStart));
      CHECK(s.blocked());
      CHECK(!s.Drop(kStart, kLeft, kLeftMouse, kScreen, false));
      CHECK(!s.Drop(kStart, kRight, kRightMouse, kScreen, true));
      CHECK(!s.Reflow(tucked, kScreen));
      CHECK(!s.Restore(tucked, kScreen));
      CHECK(!notify(!remove_forced_first, false, kStart));
      CHECK(!s.blocked());
      Same(Target(s.Detach(TuckLeft(s), kScreen)), kStart);
      CHECK(s.blocked() && !s.tucked());
      CHECK(!s.Detach(kStart, kScreen));
      CHECK(!s.SetForced(false, kStart, kScreen));
      CHECK(!s.SetPrompt(false, kStart, kScreen));
      CHECK(s.blocked());
      CHECK(!s.Drop(kStart, kLeft, kLeftMouse, kScreen, false));
      CHECK(!s.Reflow(kStart, kScreen));
    }
  }
}

void BadInputs() {
  for (auto bad : {Rect{kNaN, 0, 320, 180}, Rect{0, kInf, 320, 180},
                   Rect{0, 0, -1, 180}, Rect{0, 0, 320, -kInf},
                   Rect{0, 0, 320, 0}, Rect{0, 0, kNaN, 180},
                   Rect{1e8, 0, 320, 180}, Rect{-1e9, 0, 320, 180},
                   Rect{9999950, 0, 320, 180}, Rect{}}) {
    CHECK(!IsValid(bad));
    CHECK(!IsWindowDrag(kStart, bad) && !IsWindowDrag(bad, kStart));
    CHECK(!TuckedFrame(bad, kScreen, Edge::kRight));
    CHECK(!NearlySame(bad, bad));
    DockState s;
    CHECK(!s.Drop(kStart, bad, kLeftMouse, kScreen, false));
    CHECK(!s.Drop(bad, kLeft, kLeftMouse, kScreen, true));
    CHECK(!s.Reflow(bad, kScreen));
    Screen invalid = kScreen;
    invalid.work = bad;
    CHECK(!s.Drop(kStart, kLeft, kLeftMouse, invalid, false));
    CHECK(!s.Reflow(kLeft, invalid));
    CHECK(!s.tucked());
    invalid = kScreen;
    invalid.others.push_back(bad);
    CHECK(!TuckedFrame(kLeft, invalid, Edge::kLeft));
    TuckLeft(s);
    Same(Target(s.Restore(bad, Screen{})), kStart);
  }
  for (auto pt : {Point{kNaN, 340}, Point{0, kInf}, Point{-kInf, 0}})
    CHECK(!EdgeForDrop(kStart, kLeft, pt, kScreen));
  CHECK(!GoodScreen({kScreen.bounds, {-3, 0, 1440, 720}, {}}));
  Same(PlaceAtCorner(kStart, kScreen.work, Corner::kLowerRight, kNaN), kStart);
  Same(ClampToWorkArea(kStart, Rect{}), kStart);
  DockState lost;
  const Rect parked = TuckLeft(lost);
  CHECK(!lost.Reflow(parked, Screen{}));
  Same(Target(lost.Detach(parked, Screen{})), kStart);
}

void Corrections() {
  FrameCorrectionGuard guard;
  CHECK(guard.Allow(0));
  CHECK(guard.Allow(0.2));
  CHECK(!guard.Allow(0.4));
  CHECK(!guard.Allow(1.99));
  CHECK(guard.Allow(2.0));
  CHECK(guard.Allow(2.05));
  CHECK(!guard.Allow(2.06));
  CHECK(guard.Allow(1.0));  // monotonic clock restarted
  CHECK(!guard.Allow(kInf));
  CHECK(!guard.Allow(kNaN));
  CHECK(!guard.Allow(-1.0));
  guard = {};
  CHECK(guard.Allow(1.02));
  CHECK(guard.Allow(1.03));
  CHECK(!guard.Allow(1.04));
}

void Motion() {
  Same(Slide(kStart, kLeft, -1), kStart);
  Same(Slide(kStart, kLeft, 0), kStart);
  Same(Slide(kStart, kLeft, 1), kLeft);
  Same(Slide(kStart, kLeft, 10), kLeft);
  Same(Slide(kStart, kLeft, kNaN), kLeft);
  Same(Slide(kStart, kLeft, kInf), kLeft);
  Same(Slide(kStart, Rect{}, 0.5), kStart);
  Rect prev = kStart;
  for (int i = 1; i <= 120; ++i) {
    const Rect f = Slide(kStart, kLeft, i / 120.0);
    CHECK(f.x <= prev.x && f.x >= kLeft.x);
    CHECK(f.y <= prev.y && f.y >= kLeft.y);
    CHECK(f.width == kStart.width && f.height == kStart.height);
    prev = f;
  }
  Same(prev, kLeft);
  const Rect partial = Slide(kLeft, kStart, 0.75);
  CHECK(partial.x > kLeft.x && partial.x < kStart.x);
  CHECK(partial.y > kLeft.y && partial.y < kStart.y);
}

void RandomLayouts(std::mt19937& rng) {
  phase = "layouts";
  // Integer and half-point positions include displays left of and below zero.
  for (trial = 0; trial < kLayouts; ++trial) {
    const double x = static_cast<double>(rng() % 24001) / 2 - 6000;
    const double y = static_cast<double>(rng() % 16001) / 2 - 4000;
    const double width = 800 + rng() % 4000;
    const double height = 480 + rng() % 2400;
    const double inset = rng() % 72;
    const double bottom = rng() % 64;
    const bool right = rng() % 2 == 0;
    const Edge edge = right ? Edge::kRight : Edge::kLeft;
    const Rect bounds{x, y, width, height};
    const Rect work{x + (right ? 0 : inset), y + bottom, width - inset,
                    height - bottom - 30};
    Screen screen{bounds, work, {}};
    const double w = 180 + rng() % static_cast<int>(work.width / 3);
    const double h = 60 + rng() % static_cast<int>(work.height * 0.75);
    const Rect before{work.x + (work.width - w) / 2,
                      work.y + (work.height - h) / 2, w, h};
    const double px = x + (right ? width - 1 : 1);
    const double py = y + (rng() % static_cast<int>(height));
    const Rect after{px - w / 2, py - h / 2, w, h};
    DockState s;
    const Rect parked = Target(s.Drop(before, after, {px, py}, screen, false));
    CHECK(s.edge() == edge);
    Parked(parked, work, edge);
    CHECK(parked.width == before.width && parked.height == before.height);
    Same(Target(s.Reflow(parked, screen)), parked);
    const Rect free = Target(s.Restore(parked, screen));
    Same(free, before);
    Visible(free, work);
    CHECK(!s.tucked());
    Visible(Target(s.Drop(before, after, {px, py}, screen, true)), work);
    CHECK(!s.tucked() && !s.corner());
    screen.others.push_back({right ? x + width : x - 900, y, 900, height});
    const Rect on_seam = Target(s.Drop(before, after, {px, py}, screen, false));
    Visible(on_seam, work);
    CHECK(!s.tucked() && s.corner());
    Same(Target(s.Reflow(on_seam, screen)), on_seam);
  }
}

void RandomSessions(std::mt19937& rng) {
  phase = "event sequences";
  for (trial = 0; trial < kSessions; ++trial) {
    DockState s;
    Rect current = kStart;
    bool forced = false, prompt = false, detached = false;
    for (step = 0; step < kEvents; ++step) {
      const bool was_tucked = s.tucked();
      const bool was_blocked = forced || prompt || detached;
      auto event = rng() % 10;
      std::optional<Rect> next;
      if (step == kEvents - 8) {
        detached = true;
        next = s.Detach(current, kScreen);
        CHECK(next.has_value() == was_tucked);
      } else if (event < 4) {
        const bool right = event % 2 != 0;
        const bool command = (rng() % 7) == 0;
        next = s.Drop(current, right ? kRight : kLeft,
                      right ? kRightMouse : kLeftMouse, kScreen, command);
        CHECK(next.has_value() == (!was_blocked && !was_tucked));
        if (next)
          CHECK(s.tucked() != command);
      } else if (event == 4) {
        next = s.Restore(current, kScreen);
        CHECK(next.has_value() == was_tucked);
      } else if (event < 7) {
        forced = event == 5;
        next = s.SetForced(forced, current, kScreen);
        CHECK(next.has_value() == (was_tucked && forced));
      } else if (event < 9) {
        prompt = event == 7;
        next = s.SetPrompt(prompt, current, kScreen);
        CHECK(next.has_value() == (was_tucked && prompt));
      } else {
        next = s.Reflow(current, kScreen);
        CHECK(next.has_value() == !was_blocked);
      }
      if (next)
        current = Target(next);
      CHECK(s.blocked() == (forced || prompt || detached));
      CHECK(!s.blocked() || !s.tucked());
      CHECK(current.width == kStart.width && current.height == kStart.height);
      if (s.tucked())
        Parked(current, kScreen.work, *s.edge());
      else
        Visible(current, kScreen.work);
    }
    CHECK(s.blocked() && !s.tucked());
  }
}
}  // namespace

int main() {
  Gestures();
  Displays();
  Handoff();
  BadInputs();
  Corrections();
  Motion();
  std::mt19937 rng(kSeed);
  RandomLayouts(rng);
  RandomSessions(rng);
  std::cout << "Dock and tuck tests passed: " << kLayouts
            << " randomized display layouts, " << kSessions * kEvents
            << " state events, " << checks << " checks, seed " << kSeed
            << ".\n";
}
