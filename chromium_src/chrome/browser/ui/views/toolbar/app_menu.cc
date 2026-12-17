/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/views/toolbar/app_menu.h"

#include <memory>

#include "chrome/browser/ui/views/frame/app_menu_button.h"
#include "ui/base/ui_base_types.h"
#include "ui/color/color_id.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/menu/menu_config.h"
#include "ui/views/view_utils.h"

#include <chrome/browser/ui/views/toolbar/app_menu.cc>

namespace {

// Upstream's InMenuButtonBackground only supports circular icon buttons, which
// doesn't fit our wider text buttons.
class RectangularInMenuButtonBackground : public views::Background {
 public:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const auto state = views::AsViewClass<views::Button>(view)->GetState();
    gfx::ScopedCanvas scoped_canvas(canvas);
    if (!view->GetFlipCanvasOnPaintForRTLUI()) {
      scoped_canvas.FlipIfRTL(view->width());
    }

    const int thickness = views::MenuConfig::instance().separator_thickness;
    const gfx::Rect separator_bounds(gfx::Size(thickness, view->height()));
    ui::NativeTheme::MenuSeparatorExtraParams menu_separator;
    menu_separator.paint_rect = &separator_bounds;
    menu_separator.type = ui::VERTICAL_SEPARATOR;
    view->GetNativeTheme()->Paint(canvas->sk_canvas(), view->GetColorProvider(),
                                  ui::NativeTheme::kMenuPopupSeparator,
                                  ui::NativeTheme::kNormal, separator_bounds,
                                  ui::NativeTheme::ExtraParams(menu_separator));

    if (state == views::Button::STATE_DISABLED) {
      return;
    }
    gfx::Rect bounds = view->GetLocalBounds();
    bounds.Inset(gfx::Insets::TLBR(0, thickness, 0, 0));
    canvas->FillRect(bounds, view->GetColorProvider()->GetColor(
                                 state == views::Button::STATE_NORMAL
                                     ? ui::kColorMenuButtonBackground
                                     : ui::kColorMenuButtonBackgroundSelected));
  }
};

}  // namespace

std::unique_ptr<views::Background>
AppMenu::CreateInMenuButtonBackgroundWithLeadingBorder() {
  return std::make_unique<RectangularInMenuButtonBackground>();
}
