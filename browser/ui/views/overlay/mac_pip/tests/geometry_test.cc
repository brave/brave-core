// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "mac_pip_geometry.h"
#include <cstdlib>
#include <initializer_list>
#include <iostream>
using namespace mac_pip;

// These standalone checks must remain active in GN release builds.
void Require(bool condition) {
  if (!condition) {
    std::cerr << "Geometry check failed\n";
    std::exit(1);
  }
}

void Equal(Rect actual, Rect expected) {
  Require(actual.x == expected.x && actual.y == expected.y &&
         actual.width == expected.width && actual.height == expected.height);
}
int main() {
  const Rect work{0, 24, 1440, 850}, video{500, 400, 320, 180};
  Equal(PlaceAtCorner(video, work, Corner::kLowerLeft), {12, 36, 320, 180});
  Equal(PlaceAtCorner(video, work, Corner::kLowerRight), {1108, 36, 320, 180});
  Equal(PlaceAtCorner(video, work, Corner::kUpperLeft), {12, 682, 320, 180});
  Equal(PlaceAtCorner(video, work, Corner::kUpperRight), {1108, 682, 320, 180});
  const Rect left{-1920, -240, 1920, 1080};
  Equal(PlaceAtCorner(video, left, Corner::kUpperLeft), {-1908, 648, 320, 180});
  Equal(PlaceAtCorner(video, left, Corner::kLowerRight), {-332, -228, 320, 180});
  Require(NearestCorner({-1700, 500, 320, 180}, left) == Corner::kUpperLeft);
  Require(NearestCorner({-400, -200, 320, 180}, left) == Corner::kLowerRight);
  Equal(PlaceAtCorner(video, {20, 30, 325, 185}, Corner::kUpperRight),
        {22.5, 32.5, 320, 180});
  // An oversized PiP preserves both the top and right control edges.
  const Rect tiny{20, 30, 100, 100};
  for (Corner corner : {Corner::kLowerLeft, Corner::kLowerRight,
                        Corner::kUpperLeft, Corner::kUpperRight}) {
    Equal(PlaceAtCorner(video, tiny, corner), {-200, -50, 320, 180});
  }
  Equal(ClampToWorkArea(video, tiny), {-200, -50, 320, 180});
  Equal(ClampToWorkArea({-900, 700, 320, 180}, tiny),
        {-200, -50, 320, 180});
  Equal(ClampToWorkArea(video, {-400, -300, 100, 500}),
        {-620, 20, 320, 180});
  Equal(PlaceAtCorner(video, {-400, -300, 100, 500}, Corner::kLowerLeft),
        {-620, -288, 320, 180});
  Equal(PlaceAtCorner(video, {20, 30, 500, 100}, Corner::kLowerRight),
        {188, -50, 320, 180});
  Equal(PlaceAtCorner(video, {0, 0, 0, 0}, Corner::kUpperRight), video);
  Equal(ClampToWorkArea({1300, 0, 320, 180}, work), {1120, 24, 320, 180});
  Equal(ClampToWorkArea({-3000, -500, 320, 180}, left), {-1920, -240, 320, 180});
  Equal(ClampToWorkArea(video, work), video);
  Require(IsWindowDrag(video, {520, 410, 320, 180}));
  Require(!IsWindowDrag(video, {501, 400, 320, 180}));
  Require(!IsWindowDrag(video, {520, 410, 340, 180}));
  Require(!IsWindowDrag(video, {520, 410, 0, 180}));
  std::cout << "Geometry tests passed\n";
}
