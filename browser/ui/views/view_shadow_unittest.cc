/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/view_shadow.h"

#include "chrome/test/views/chrome_views_test_base.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/view.h"

namespace {

constexpr ViewShadow::ShadowParameters kShadow{.offset_x = 0,
                                               .offset_y = 1,
                                               .blur_radius = 4,
                                               .shadow_color = SK_ColorBLACK};

}  // namespace

using ViewShadowTest = ChromeViewsTestBase;

TEST_F(ViewShadowTest, LayerlessHostGetsNonOpaqueLayer) {
  views::View view;
  ViewShadow shadow(&view, gfx::RoundedCornersF(8), kShadow);

  ASSERT_TRUE(view.layer());
  EXPECT_FALSE(view.layer()->fills_bounds_opaquely());
}

TEST_F(ViewShadowTest, HostWithOpaqueLayerBecomesNonOpaque) {
  views::View view;
  view.SetPaintToLayer();
  ASSERT_TRUE(view.layer()->fills_bounds_opaquely());

  ViewShadow shadow(&view, gfx::RoundedCornersF(8), kShadow);

  EXPECT_FALSE(view.layer()->fills_bounds_opaquely());
}
