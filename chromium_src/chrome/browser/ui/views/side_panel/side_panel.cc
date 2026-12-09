// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at http://mozilla.org/MPL/2.0/.

#include "chrome/browser/ui/views/side_panel/side_panel.h"

#include "brave/browser/ui/color/brave_color_id.h"
#include "brave/browser/ui/views/side_panel/side_panel_utils.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/border.h"
#include "ui/views/painter.h"

#include <chrome/browser/ui/views/side_panel/side_panel.cc>

namespace {

// Applies the current rounded-corner values to every direct child of the
// content parent view. Used when the pref changes or the panel opens with
// existing content (so OnChildViewAdded never fired with the new values).
void UpdateContentWrapperChildCorners(views::View* content_parent_view,
                                      BrowserView* browser_view) {
  // ContentParentView hosts multiple content view and shows at once.
  CHECK(content_parent_view->GetUseDefaultFillLayout());

  auto corners = brave::GetPanelContentsRoundedCorners(browser_view);
  for (views::View* child : content_parent_view->children()) {
    // If the child is a WebView or paints to a layer, round its corners.
    if (views::IsViewClass<views::WebView>(child)) {
      views::AsViewClass<views::WebView>(child)
          ->holder()
          ->SetNativeViewCornerRadii(corners);
    }
    // Try to detect if the child is a views::View wrapper of a WebView. If so,
    // round its corners.
    if (child->children().size() == 1 &&
        views::IsViewClass<views::WebView>(child->children()[0])) {
      views::AsViewClass<views::WebView>(child->children()[0])
          ->holder()
          ->SetNativeViewCornerRadii(corners);
    }
    if (child->layer()) {
      child->layer()->SetIsFastRoundedCorner(true);
      child->layer()->SetRoundedCornerRadius(corners);
    }
  }
}

// Paints a 1px rounded outline that wraps the header (if any) and content
// together.
//
// Why this needs two separate Insets (|layout_insets_| for GetInsets(),
// |outline_insets_| for Paint()) instead of one: `header_view_` has no layout
// slot of its own. BraveSidePanelHeader::Layout()
// (brave/browser/ui/views/side_panel/brave_side_panel_header.cc) derives its
// bounds purely by reading `parent()->GetContentsBounds()` -- i.e. this
// SidePanel's content rect, which is `GetLocalBounds().Inset(GetInsets())`
// (ui/views/view.cc) -- and placing itself directly *above* that:
// `y = contents_bounds.y() - header_height`. So the top inset returned by
// GetInsets() does double duty: it reserves `header_height` rows for the
// header to back-fill by positioning itself within them, *plus* one more
// outline gap so there's room left over above the header for the ring. The
// ring itself should wrap the header, not sit below it, so its own top needs
// just the gap -- not `header_height` again. That's the entire reason the two
// Insets diverge, and only on top: the other three sides are identical
// because nothing else derives its position from GetContentsBounds() and
// "borrows" part of the reserved margin the way the header does.
class SidePanelOutlineBorder : public views::Border {
 public:
  SidePanelOutlineBorder(const gfx::Insets& layout_insets,
                         const gfx::Insets& outline_insets,
                         const gfx::RoundedCornersF& shape_corner_radii,
                         const ui::ColorProvider* color_provider)
      : layout_insets_(layout_insets),
        outline_insets_(outline_insets),
        outline_corner_radii_(shape_corner_radii.upper_left() +
                                  kRoundedCornersContentsOutlineThickness,
                              shape_corner_radii.upper_right() +
                                  kRoundedCornersContentsOutlineThickness,
                              shape_corner_radii.lower_right() +
                                  kRoundedCornersContentsOutlineThickness,
                              shape_corner_radii.lower_left() +
                                  kRoundedCornersContentsOutlineThickness) {
    RebuildPainter(color_provider);
  }
  SidePanelOutlineBorder(const SidePanelOutlineBorder&) = delete;
  SidePanelOutlineBorder& operator=(const SidePanelOutlineBorder&) = delete;
  ~SidePanelOutlineBorder() override = default;

  // views::Border:
  void Paint(const views::View& view, gfx::Canvas* canvas) override {
    if (!painter_) {
      return;
    }
    gfx::Rect outline_bounds = view.GetLocalBounds();
    outline_bounds.Inset(outline_insets_ -
                         gfx::Insets(kRoundedCornersContentsOutlineThickness));
    views::Painter::PaintPainterAt(canvas, painter_.get(), outline_bounds);
  }
  gfx::Insets GetInsets() const override { return layout_insets_; }
  gfx::Size GetMinimumSize() const override { return gfx::Size(); }
  void OnViewThemeChanged(views::View* view) override {
    RebuildPainter(view->GetColorProvider());
  }

 private:
  void RebuildPainter(const ui::ColorProvider* color_provider) {
    if (!color_provider) {
      return;
    }
    painter_ = views::Painter::CreateRoundRectWith1PxBorderPainter(
        color_provider->GetColor(kColorToolbar),
        color_provider->GetColor(kColorBraveContentsOutline),
        outline_corner_radii_, SkBlendMode::kSrc, /*antialias=*/true,
        /*should_border_scale=*/true);
  }

  const gfx::Insets layout_insets_;
  const gfx::Insets outline_insets_;
  const gfx::RoundedCornersF outline_corner_radii_;
  std::unique_ptr<views::Painter> painter_;
};

}  // namespace

void SidePanel::UpdateBorderInsets(const gfx::Insets& insets) {
  // Re-apply corners to existing content: the pref or header state changed.
  UpdateContentWrapperChildCorners(GetContentParentView(), browser_view_);

  // The header has no layout slot of its own: it positions itself directly
  // above GetContentsBounds() (see BraveSidePanelHeader::Layout()), so the
  // layout insets reserve its height on top of the outline insets for it to
  // back-fill. The outline wraps the header and the content as one shape, so
  // it only needs the gap.
  auto* header_view = GetHeaderView<views::View>();
  const int header_height =
      header_view ? header_view->GetPreferredSize().height() : 0;
  gfx::Insets layout_insets = insets;
  layout_insets.set_top(insets.top() + header_height);

  SetBorder(std::make_unique<SidePanelOutlineBorder>(
      layout_insets, insets,
      brave::GetPanelContentsRoundedCorners(browser_view_,
                                            /*flatten_top_for_header=*/false),
      GetColorProvider()));
}
