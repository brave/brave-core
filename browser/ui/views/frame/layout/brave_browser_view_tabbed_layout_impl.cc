/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/frame/layout/brave_browser_view_tabbed_layout_impl.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/i18n/rtl.h"
#include "base/numerics/safe_conversions.h"
#include "brave/browser/ui/views/brave_layout_provider.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/infobars/brave_infobar_container_view.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/bookmarks/bookmark_bar_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/custom_floating_corner.h"
#include "chrome/browser/ui/views/frame/layout/browser_view_layout_delegate.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/infobars/infobar_container_view.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "ui/gfx/geometry/outsets.h"
#include "ui/views/border.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view_utils.h"

#if BUILDFLAG(ENABLE_SIDEBAR)
#include "brave/browser/ui/views/sidebar/sidebar_container_view.h"
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

BraveBrowserViewTabbedLayoutImpl::BraveBrowserViewTabbedLayoutImpl(
    std::unique_ptr<BrowserViewLayoutDelegate> delegate,
    BrowserViewLayoutViews views)
    : BrowserViewTabbedLayoutImpl(std::move(delegate), std::move(views)) {}

BraveBrowserViewTabbedLayoutImpl::~BraveBrowserViewTabbedLayoutImpl() = default;

void BraveBrowserViewTabbedLayoutImpl::ConfigureTopContainerBackground(
    const BrowserLayoutParams& params,
    CustomCornersBackground* background) {
  BrowserViewTabbedLayoutImpl::ConfigureTopContainerBackground(params,
                                                               background);

  // The upstream vertical tab strip abuts the top container's trailing edge
  // when it's placed on the trailing side, so only the leading corner is the
  // window's corner, unless the strip is pushed down by the trailing caption
  // buttons.
  if (views().vertical_tab_strip_region_view &&
      delegate().GetTabStripType() == TabStripType::kVertical &&
      !IsVerticalTabStripLeading()) {
    CustomCornersBackground::Corners corners;
    corners[CornerOrientation::kTopLeading] =
        background->GetWindowCorner(/*upper=*/true);
    if (!params.trailing_exclusion.IsEmpty()) {
      corners[CornerOrientation::kTopTrailing] =
          background->GetWindowCorner(/*upper=*/true);
    }
    background->SetCorners(corners);
  }

#if BUILDFLAG(IS_LINUX)
  // Curve top container corners like window corner as it's top-most UI
  // in vertical tabs.
  if (delegate().ShouldShowVerticalTabs() &&
      !delegate().ShouldShowWindowTitleForVerticalTabs()) {
    CustomCornersBackground::Corners corners;
    corners[CornerOrientation::kTopTrailing] =
        background->GetWindowCorner(/*upper=*/true);
    corners[CornerOrientation::kTopLeading] =
        background->GetWindowCorner(/*upper=*/true);
    background->SetCorners(corners);
  }
#endif  // BUILDFLAG(IS_LINUX)

  // In focus mode, the horizontal tab strip is reparented into the top
  // container. Since the tab strip does not paint its own background, the top
  // container background must be set to the frame color instead of the toolbar
  // background color.
  if (IsParentedTo(views().horizontal_tab_strip_region_view,
                   views().top_container)) {
    if (!delegate().ShouldShowVerticalTabs()) {
      background->SetPrimaryColor(ui::kColorFrameActive);
    }
  }
}

// static
gfx::Rect BraveBrowserViewTabbedLayoutImpl::ComputeSidebarBounds(
    bool sidebar_leading,
    int sidebar_width,
    int outer_left,
    int outer_right,
    int y,
    int height) {
  const int x = sidebar_leading ? outer_left : outer_right - sidebar_width;
  return gfx::Rect(x, y, sidebar_width, height);
}

// static
gfx::Rect BraveBrowserViewTabbedLayoutImpl::ComputeAdjustedPanelBounds(
    bool sidebar_leading,
    const gfx::Rect& sidebar_bounds,
    const gfx::Rect& panel_bounds,
    const gfx::Rect& visual_client_area) {
  // The upstream layout animates the panel's open/close by sliding panel.x
  // between the browser edge (hidden) and the target width (shown), keeping the
  // bounds width fixed. We translate that whole slide by a constant offset so
  // it plays out against the sidebar's inner edge instead of the browser edge.
  //
  // A constant shift preserves the animation — overwriting panel.x outright
  // would pin the bounds to a fixed rectangle and flatten the slide (the panel
  // would pop to fully-open and overlap the still-animating contents). The
  // offset is the gap between the upstream anchor edge (|visual_client_area|,
  // the same rect upstream used to place |panel_bounds|) and the sidebar's
  // inner edge. Because |sidebar_bounds| is already inset for any vertical tab
  // on the same side, the offset is correct in every VT configuration.
  //
  // The sidebar and the upstream panel share the alignment pref, so
  // `sidebar_leading` matches upstream's `side_panel_leading`.
  gfx::Rect result = panel_bounds;
  if (sidebar_leading) {
    // Slide anchored to the sidebar's trailing (right) edge.
    result.Offset(sidebar_bounds.right() - visual_client_area.x(), 0);
  } else {
    // Slide anchored to the sidebar's leading (left) edge.
    result.Offset(sidebar_bounds.x() - visual_client_area.right(), 0);
  }
  return result;
}

// static
gfx::Rect BraveBrowserViewTabbedLayoutImpl::ComputeAdjustedInfobarBounds(
    const gfx::Rect& current_bounds,
    const gfx::Rect& visual_client_area,
    std::optional<gfx::Insets> vtab_insets) {
  gfx::Rect bounds = current_bounds;
  // A leading side panel shifts |current_bounds.x()| right (not just narrows
  // it), so width alone isn't enough to undo it.
  bounds.set_x(visual_client_area.x());
  bounds.set_width(visual_client_area.width());
  if (vtab_insets) {
    bounds.Inset(*vtab_insets);
  }
  return bounds;
}

gfx::Size BraveBrowserViewTabbedLayoutImpl::GetMinimumSize(
    const views::View* host) const {
  // Start with the parent's minimum size calculation
  gfx::Size min_size = BrowserViewTabbedLayoutImpl::GetMinimumSize(host);

#if BUILDFLAG(ENABLE_SIDEBAR)
  // Add sidebar width if present
  if (views().sidebar_container &&
      views().sidebar_container->IsSidebarVisible()) {
    const int sidebar_min_width =
        views().sidebar_container->GetMinimumSize().width();
    min_size.set_width(min_size.width() + sidebar_min_width);
  }
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

  return min_size;
}

BrowserViewTabbedLayoutImpl::ProposedLayout
BraveBrowserViewTabbedLayoutImpl::CalculateProposedLayout(
    const BrowserLayoutParams& params) const {
  // Get the base layout from parent class
  ProposedLayout layout =
      BrowserViewTabbedLayoutImpl::CalculateProposedLayout(params);

  if (views().vertical_tab_strip_region_view &&
      delegate().GetTabStripType() == TabStripType::kVertical &&
      !views().vertical_tab_strip_region_view->IsVerticalTabStripLeading()) {
    MoveUpstreamVerticalTabStripToTrailingSide(layout, params);
  }

  if (IsParentedToAndVisible(views().focus_mode_title_bar,
                             views().browser_view)) {
    // Place the title bar at the top of the client area. `params` here is the
    // original client area, so its top is the true frame top. The space below
    // the title bar is reserved in `DoPreLayoutComputations`, which insets a
    // copy of the params that upstream uses to lay out the rest of the browser
    // view.
    auto& client_area = params.visual_client_area;
    gfx::Rect title_bar_bounds(
        client_area.x(), client_area.y(), client_area.width(),
        views().focus_mode_title_bar->GetPreferredSize().height());
    layout.AddChild(views().focus_mode_title_bar, title_bar_bounds);
  }

  // Upstream only makes |main_background_region| visible when the panel opens
  // because the contents area has margins around it. We need it to always be
  // visible when rounded corners are enabled.
  if (delegate().ShouldUseBraveWebViewRoundedCornersForContents()) {
    if (auto* main_background_layout =
            layout.GetLayoutFor(views().main_background_region)) {
      main_background_layout->visibility = true;
    }
  }

  // Retrieve contents container proposed bounds.
  auto* contents_layout = layout.GetLayoutFor(views().multi_contents_view);
  CHECK(contents_layout);

  // Apply vertical tab strip insets for contents container BEFORE laying out
  // sidebar, so the sidebar is positioned adjacent to (not underneath) the
  // vertical tab strip when it's on the right. This is because sidebar is laid
  // out depending on the contents_layout->bounds.
  if (views().vertical_tab_strip_host && delegate().ShouldShowVerticalTabs()) {
    contents_layout->bounds.Inset(GetInsetsConsideringVerticalTabHost());
  }

  // Handle sidebar and adjust contents container bounds. This should be done
  // BEFORE calling `InsetContentsContainerBounds()` so that the contents
  // container's final bounds is updated considering the sidebar's bounds.
  CalculateSideBarLayout(layout, params);

  // Update contents container bounds considering other views like sidebar and
  // vertical tab strip. when the other views are visible, contents container's
  // final bounds will be smaller than the original bounds.
  InsetContentsContainerBounds(layout);

  // Proposed layout for the Brave vertical tab strip host.
  if (delegate().ShouldShowVerticalTabs()) {
    CalculateBraveVerticalTabStripLayout(layout, params);
  } else if (views().vertical_tab_strip_host) {
    // This is Brave specific view so the layout shouldn't be populated by
    // upstream's logic.
    CHECK(!layout.GetLayoutFor(views().vertical_tab_strip_host));
    layout.AddChild(views().vertical_tab_strip_host, gfx::Rect(), false);
  }

  AdjustInfobarLayout(layout, params);

  return layout;
}

// Upstream always lays out the vertical tab strip, and everything that is
// inset for it, as if the strip was on the leading side (the content insets are
// handled by a small rewrite of the upstream layout). This moves the strip
// itself to the trailing side.
void BraveBrowserViewTabbedLayoutImpl::
    MoveUpstreamVerticalTabStripToTrailingSide(
        ProposedLayout& layout,
        const BrowserLayoutParams& params) const {
  VerticalTabStripRegionView* region_view =
      views().vertical_tab_strip_region_view;

  ProposedLayout* tab_strip_layout = layout.GetLayoutFor(region_view);
  CHECK(tab_strip_layout);

  gfx::Rect bounds = tab_strip_layout->bounds;
  bounds.set_x(params.visual_client_area.right() - bounds.width());

  // Upstream offsets the strip below the leading exclusion only while it's
  // collapsed (the offset is animated and is 0 when expanded), so undo exactly
  // the offset it applied. Other offsets (e.g. the separator inset in
  // fullscreen) are kept. Then always place the strip below the trailing
  // exclusion (e.g. the caption buttons on Windows/Linux), as the top container
  // can't lay its buttons out around trailing caption buttons.
  const int top_offset = bounds.y() - params.visual_client_area.y();
  if (top_offset > 0 && !params.leading_exclusion.IsEmpty()) {
    bounds.Outset(gfx::Outsets::TLBR(top_offset, 0, 0, 0));
  }
  bounds.Inset(gfx::Insets::TLBR(
      base::ClampCeil(params.trailing_exclusion.ContentWithPadding().height()),
      0, 0, 0));
  tab_strip_layout->bounds = bounds;

  // The strip is below the trailing caption buttons, so extend the top
  // container's background to the trailing edge to fill the corner above the
  // strip, so that the caption buttons look laid over it. This mirrors what
  // upstream does for the leading caption buttons when the strip is collapsed.
  // Only the container grows; its children keep their bounds.
  if (!params.trailing_exclusion.IsEmpty()) {
    if (auto* top_container_layout = layout.GetLayoutFor(views().top_container);
        top_container_layout && !top_container_layout->bounds.IsEmpty()) {
      top_container_layout->bounds.set_width(params.visual_client_area.right() -
                                             top_container_layout->bounds.x());
    }
  }

  // Upstream set these while the strip was still on the leading side, so
  // recompute them for its final bounds:
  //  * Caption button width: the leading caption buttons are now on the other
  //    side of the window, so they no longer cover the top container.
  //  * Toolbar height: measured from the strip's final top so the top
  //    container's buttons align with the toolbar.
  //  * Transition button opacity: upstream only fades the collapse/unfocus
  //    buttons to avoid those caption buttons, so keep them opaque.
  region_view->SetCaptionButtonWidthForLayout(0);
  int toolbar_height = 0;
  if (auto toolbar_bounds =
          layout.GetBoundsFor(views().toolbar, views().browser_view)) {
    toolbar_height = toolbar_bounds->bottom() - bounds.y();
  }
  region_view->SetToolbarHeightForLayout(std::max(0, toolbar_height));
  region_view->SetTransitionButtonOpacity(1.0f);

  if (auto* const backdrop_layout = layout.GetLayoutFor(
          views().vertical_tab_strip_background_blur_backdrop)) {
    backdrop_layout->bounds = bounds;
  }

  // Upstream lays the corners out next to the strip's trailing edge, i.e. as if
  // the strip was on the leading side. Move them to the content-facing side.
  auto update_corner = [&](CustomFloatingCorner* corner, bool top) {
    if (!corner) {
      return;
    }
    ProposedLayout* corner_layout = layout.GetLayoutFor(corner);
    CHECK(corner_layout);

    // outsets the bounds by the stroke thickness on the strip side.
    const int corner_width =
        corner_layout->bounds.width() - views::Separator::kThickness;
    gfx::Rect bounds = corner_layout->bounds;
    bounds.set_x(tab_strip_layout->bounds.x() - corner_width);
    if (top) {
      bounds.set_y(tab_strip_layout->bounds.y());
    }
    corner_layout->bounds = bounds;
  };

  update_corner(views().vertical_tab_strip_top_corner, /*top=*/true);
  update_corner(views().vertical_tab_strip_bottom_corner, /*top=*/false);
}

void BraveBrowserViewTabbedLayoutImpl::AdjustInfobarLayout(
    ProposedLayout& layout,
    const BrowserLayoutParams params) const {
  if (!IsParentedTo(views().infobar_container, views().browser_view) ||
      !delegate().IsInfobarVisible()) {
    return;
  }

  auto* infobar_layout = layout.GetLayoutFor(views().infobar_container);
  CHECK(infobar_layout);

  infobar_layout->bounds = ComputeAdjustedInfobarBounds(
      infobar_layout->bounds, params.visual_client_area,
      views().vertical_tab_strip_host
          ? std::make_optional(GetInsetsConsideringVerticalTabHost())
          : std::nullopt);

  infobar_layout->bounds.Inset(GetInfobarMargins());
}

gfx::RoundedCornersF
BraveBrowserViewTabbedLayoutImpl::CalculateInfobarCornerRadii() const {
  if (!delegate().ShouldUseBraveWebViewRoundedCornersForContents()) {
    return {};
  }

  return gfx::RoundedCornersF(
      views::LayoutProvider::Get()->GetCornerRadiusMetric(
          ExtendedShapeContextTokens::kRoundedCornersBorderRadius));
}

gfx::Rect BraveBrowserViewTabbedLayoutImpl::CalculateTopContainerLayout(
    ProposedLayout& layout,
    BrowserLayoutParams params,
    bool needs_exclusion) const {
  gfx::Rect bounds = BrowserViewTabbedLayoutImpl::CalculateTopContainerLayout(
      layout, params, needs_exclusion);

  if (!delegate().ShouldShowVerticalTabs()) {
    return bounds;
  }

  // Adjust bookmark bar layout if vertical tabs are shown. i.e. sets insets to
  // bookmark_bar considering vertical tab strip. On macOS, the insets can have
  // bottom insets but it doesn't need for info bar.
  if (ShouldPushBookmarkBarForVerticalTabs()) {
    auto* bookmark_layout = layout.GetLayoutFor(views().bookmark_bar);
    // bookmark layout should be populated by upstream's logic.
    CHECK(bookmark_layout);
    if (bookmark_layout && bookmark_layout->visibility.value_or(true)) {
      gfx::Insets insets = GetInsetsConsideringVerticalTabHost();
      insets.set_bottom(0);
      bookmark_layout->bounds.Inset(insets);
    }
  }

  return bounds;
}

void BraveBrowserViewTabbedLayoutImpl::DoPreLayoutComputations(
    const BrowserLayoutParams& params) {
  BrowserLayoutParams browser_params = params;

  // In FocusMode, the titlebar appears at the top of the browser view. Reserve
  // space for it by insetting the top of this params copy, which upstream
  // stores and uses to lay out the rest of the browser view. The title bar
  // itself is positioned from the un-inset params in `CalculateProposedLayout`.
  if (IsParentedToAndVisible(views().focus_mode_title_bar,
                             views().browser_view)) {
    browser_params.SetTop(
        views().focus_mode_title_bar->GetPreferredSize().height());
  }

  BrowserViewTabbedLayoutImpl::DoPreLayoutComputations(browser_params);
}

void BraveBrowserViewTabbedLayoutImpl::DoPostLayoutVisualAdjustments(
    const BrowserLayoutParams& params) {
  BrowserViewTabbedLayoutImpl::DoPostLayoutVisualAdjustments(params);
  UpdateInsetsForVerticalTabStrip();
  delegate().UpdateContentsCornerRadii(CalculateContentsCornerRadii(),
                                       CalculateWebPanelCornerRadii());

  if (auto* infobar_container = views::AsViewClass<BraveInfoBarContainerView>(
          views().infobar_container.get())) {
    const bool rounded =
        delegate().IsInfobarVisible() &&
        delegate().ShouldUseBraveWebViewRoundedCornersForContents();
    infobar_container->SetRoundedBorderEnabled(rounded,
                                               CalculateInfobarCornerRadii());
  }

  UpdateVerticalTabStripCorners(params);
  UpdateSidePanelBorder();

  if (delegate().GetTabStripType() == TabStripType::kVertical) {
    return;
  }

  auto* const toolbar_background =
      static_cast<CustomCornersBackground*>(views().toolbar->background());
  CustomCornersBackground::Corners toolbar_corners;

  // Without a horizontal tab strip or window title bar above it, the toolbar
  // should not round its top corners with frame-colored cutouts.
  if (delegate().ShouldShowVerticalTabs() &&
      !delegate().ShouldShowWindowTitleForVerticalTabs()) {
#if BUILDFLAG(IS_LINUX)
    // Curve the toolbar corners to match the window corners, since the toolbar
    // is the topmost UI.
    toolbar_corners[CornerOrientation::kTopTrailing] =
        toolbar_background->GetWindowCorner(/*upper=*/true);
    toolbar_corners[CornerOrientation::kTopLeading] =
        toolbar_background->GetWindowCorner(/*upper=*/true);
#endif  // BUILDFLAG(IS_LINUX)
    toolbar_background->SetCorners(toolbar_corners);
    return;
  }

  toolbar_corners[CornerOrientation::kTopTrailing].type =
      CustomCornersBackground::CornerType::kRoundedWithBackground;
  toolbar_corners[CornerOrientation::kTopLeading].type =
      CustomCornersBackground::CornerType::kRoundedWithBackground;
  toolbar_background->SetCorners(toolbar_corners);
}

void BraveBrowserViewTabbedLayoutImpl::UpdateVerticalTabStripCorners(
    const BrowserLayoutParams& params) {
  if (!views().vertical_tab_strip_region_view ||
      delegate().GetTabStripType() != TabStripType::kVertical) {
    return;
  }

  // Upstream only ever sets leading-side corner orientation/corners, so set
  // them for the strip's actual side here, after upstream has applied its
  // own.
  const bool leading =
      views().vertical_tab_strip_region_view->IsVerticalTabStripLeading();
  if (views().vertical_tab_strip_top_corner) {
    views().vertical_tab_strip_top_corner->SetOrientation(
        leading ? CornerOrientation::kTopLeading
                : CornerOrientation::kTopTrailing);
  }
  if (views().vertical_tab_strip_bottom_corner) {
    views().vertical_tab_strip_bottom_corner->SetOrientation(
        leading ? CornerOrientation::kBottomLeading
                : CornerOrientation::kBottomTrailing);
  }
  // When the window title bar is shown, the strip sits below it rather than at
  // the window's top edge, so its top corner shouldn't follow the window's
  // rounded corner. Otherwise, the frame shows through the cut-out.
  const bool show_title = delegate().ShouldShowWindowTitleForVerticalTabs();
  auto* const vertical_tabs_background =
      views()
          .vertical_tab_strip_region_view->background()
          ->AsA<CustomCornersBackground>();
  if (!leading) {
    CustomCornersBackground::Corners corners;
    if (!show_title && params.trailing_exclusion.IsEmpty()) {
      corners[CornerOrientation::kTopTrailing] =
          vertical_tabs_background->GetWindowCorner(/*upper=*/true);
    }
    corners[CornerOrientation::kBottomTrailing] =
        vertical_tabs_background->GetWindowCorner(/*upper=*/false);
    vertical_tabs_background->SetCorners(corners);
  } else if (show_title) {
    CustomCornersBackground::Corners corners =
        vertical_tabs_background->GetCorners();
    corners[CornerOrientation::kTopLeading] = {};
    vertical_tabs_background->SetCorners(corners);
  }
}

void BraveBrowserViewTabbedLayoutImpl::CalculateBraveVerticalTabStripLayout(
    ProposedLayout& layout,
    const BrowserLayoutParams& params) const {
  CHECK(views().vertical_tab_strip_host);

  // This is Brave specific view so the layout shouldn't be populated by
  CHECK(!layout.GetLayoutFor(views().vertical_tab_strip_host));

  if (!delegate().ShouldShowVerticalTabs()) {
    layout.AddChild(views().vertical_tab_strip_host, gfx::Rect());
    return;
  }

  // Compute the top edge based on the proposed bounds of bookmark/infobar/top
  // container, not the current view bounds.
  auto get_vertical_tabs_top = [&]() -> int {
    // In focus mode the top chrome slides over the contents area rather than
    // pushing it down. Anchor the vertical tab strip to the top of the
    // contents bounds so it stays full-height and the revealed top views
    // overlay it.
    if (!IsParentedTo(views().top_container, views().browser_view)) {
      auto* contents_layout = layout.GetLayoutFor(views().multi_contents_view);
      CHECK(contents_layout);
      return contents_layout->bounds.y();
    }

    if (ShouldPushBookmarkBarForVerticalTabs()) {
      CHECK(views().bookmark_bar);
      auto* bookmark_layout = layout.GetLayoutFor(views().bookmark_bar);
      CHECK(bookmark_layout);
      return bookmark_layout->bounds.y();
    }

    if (delegate().IsInfobarVisible()) {
      CHECK(views().infobar_container);
      const auto* infobar_layout =
          layout.GetLayoutFor(views().infobar_container);
      CHECK(infobar_layout);
      return infobar_layout->bounds.y();
    }

    CHECK(views().top_container);
    if (auto* top_layout = layout.GetLayoutFor(views().top_container)) {
      return top_layout->bounds.bottom() - GetContentsMargins().top();
    }

    return GetContentsMargins().top();
  };

  gfx::Rect vertical_tab_strip_bounds = views().browser_view->GetLocalBounds();
  vertical_tab_strip_bounds.SetVerticalBounds(
      get_vertical_tabs_top(), vertical_tab_strip_bounds.bottom());

  const int width = views().vertical_tab_strip_host->GetPreferredSize().width();
  if (!IsVerticalTabStripLeading()) {
    vertical_tab_strip_bounds.set_x(vertical_tab_strip_bounds.right() - width);
  }
  vertical_tab_strip_bounds.set_width(width);

  layout.AddChild(views().vertical_tab_strip_host, vertical_tab_strip_bounds);
}

void BraveBrowserViewTabbedLayoutImpl::CalculateSideBarLayout(
    ProposedLayout& layout,
    const BrowserLayoutParams& params) const {
#if BUILDFLAG(ENABLE_SIDEBAR)
  if (!views().sidebar_container) {
    return;
  }

  auto* contents_layout = layout.GetLayoutFor(views().multi_contents_view);
  CHECK(contents_layout);

  gfx::Rect contents_bounds = contents_layout->bounds;

  const bool sidebar_leading = IsSidebarLeading();

  // The sidebar is always the outermost element on its side (only the vertical
  // tab, when on the same side, sits further out).
  //
  // All bounds here are in stored coordinates; `leading` is the lowest-X edge
  // (rendered on the visual right in RTL).
  //
  // Desired layout (sidebar trailing):
  //   [vertical_tab] [contents] [panel] [sidebar]
  //   [contents] [panel] [sidebar] [vertical_tab]
  // Desired layout (sidebar leading):
  //   [vertical_tab] [sidebar] [panel] [contents]
  //   [sidebar] [panel] [contents] [vertical_tab]
  //
  // sidebar_container holds only the control view; the upstream side panel is a
  // direct child of browser_view positioned separately by the adjust_panel
  // lambda below.

  // Vertical tab is outermost when on the same side as the sidebar.
  const bool vtab_on_same_side_as_sidebar =
      sidebar_leading == IsVerticalTabStripLeading();
  int vtab_width = 0;
  bool is_upstream_vtab = false;
  if (vtab_on_same_side_as_sidebar) {
    if (views().vertical_tab_strip_host &&
        delegate().ShouldShowVerticalTabs()) {
      vtab_width = views().vertical_tab_strip_host->GetPreferredSize().width();
    } else {
      // Upstream's vertical tab strip. Upstream's layout has already excluded
      // it from the contents and the side panel's anchor, but the sidebar is
      // positioned against the browser edges.
      vtab_width = GetUpstreamVerticalTabStripWidth();
      is_upstream_vtab = true;
    }
  }

  // Outer available edges, inset for any vertical tab on the same side.
  const gfx::Rect browser_bounds = views().browser_view->GetLocalBounds();
  const int outer_left =
      browser_bounds.x() + (sidebar_leading ? vtab_width : 0);
  const int outer_right =
      browser_bounds.right() - (sidebar_leading ? 0 : vtab_width);

  const int sidebar_width =
      views().sidebar_container->GetPreferredSize().width();
  const gfx::Rect sidebar_bounds = ComputeSidebarBounds(
      sidebar_leading, sidebar_width, outer_left, outer_right,
      contents_bounds.y(), contents_bounds.height());

  // Shift upstream side panels inward so they sit between the contents and the
  // sidebar control.
  auto adjust_panel = [&](SidePanel* panel) {
    if (!panel) {
      return;
    }
    auto* panel_layout = layout.GetLayoutFor(panel);
    if (!panel_layout) {
      return;
    }
    // Upstream anchored the panel to the area excluding its vertical tab strip.
    gfx::Rect anchor_area = params.visual_client_area;
    if (is_upstream_vtab) {
      anchor_area.Inset(sidebar_leading
                            ? gfx::Insets::TLBR(0, vtab_width, 0, 0)
                            : gfx::Insets::TLBR(0, 0, 0, vtab_width));
    }
    panel_layout->bounds = ComputeAdjustedPanelBounds(
        sidebar_leading, sidebar_bounds, panel_layout->bounds, anchor_area);
    // The upstream layout offsets the panel -1px above the contents to overlap
    // the toolbar separator. Brave doesn't need that overlap; align the panel's
    // vertical extent with the contents container instead.
    panel_layout->bounds.set_y(contents_bounds.y());
    panel_layout->bounds.set_height(contents_bounds.height());
  };
  adjust_panel(views().side_panel.get());

  // Reduce contents bounds by the sidebar width on the sidebar side.
  if (sidebar_leading) {
    contents_bounds.Inset(gfx::Insets().set_left(sidebar_width));
  } else {
    contents_bounds.Inset(gfx::Insets().set_right(sidebar_width));
  }

#if BUILDFLAG(IS_MAC)
  // On Mac, an empty-width rect for the contents web view can crash
  // `StatusBubbleViews` (its width is one third of the base view, so set 3
  // to guarantee a minimum width of 1).
  if (contents_bounds.width() <= 0) {
    contents_bounds.set_width(3);
  }
#endif

  contents_layout->bounds = contents_bounds;

  // This is a Brave-specific view; upstream must not have populated it.
  CHECK(views().sidebar_container);
  layout.AddChild(views().sidebar_container, sidebar_bounds);
#endif  // BUILDFLAG(ENABLE_SIDEBAR)
}

void BraveBrowserViewTabbedLayoutImpl::InsetContentsContainerBounds(
    ProposedLayout& layout) const {
  auto* contents_layout = layout.GetLayoutFor(views().multi_contents_view);
  if (!contents_layout) {
    return;
  }

  gfx::Rect contents_container_bounds = contents_layout->bounds;

  // Control contents's margin with sidebar & vertical tab state.
  gfx::Insets contents_margins = GetContentsMargins();

  // Don't need to have additional contents margin for rounded corners
  // in tab-initiated fullscreen. Web contents occupies whole screen.
  if (delegate().IsFullscreenForTab()) {
    contents_container_bounds.Inset(contents_margins);
    contents_layout->bounds = contents_container_bounds;
    return;
  }

  // The vertical tab strip and the sidebar already pad themselves from the
  // contents, so a margin on the side they occupy would double the gap. Only
  // window-facing sides keep one.
  if (delegate().ShouldShowVerticalTabs() &&
      (views().vertical_tab_strip_host &&
       views().vertical_tab_strip_host->GetPreferredSize().width() != 0) &&
      !delegate().IsFullscreenForBrowser()) {
    if (IsVerticalTabStripLeading()) {
      contents_margins.set_left(0);
    } else {
      contents_margins.set_right(0);
    }
  }

  // Likewise on the alignment side: whichever of the sidebar or the side panel
  // abuts the contents there owns the gap. The panel reserves it as border
  // insets so its resize strip has room (see
  // CalculateSidePanelInsets()).
#if BUILDFLAG(ENABLE_SIDEBAR)
  if (views().sidebar_container &&
      (views().sidebar_container->IsSidebarVisible() ||
       delegate().IsContentTypeSidePanelVisible())) {
    if (IsSidebarLeading()) {
      contents_margins.set_left(0);
    } else {
      contents_margins.set_right(0);
    }
  }
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

  contents_container_bounds.Inset(contents_margins);
  contents_layout->bounds = contents_container_bounds;
}

void BraveBrowserViewTabbedLayoutImpl::UpdateInsetsForVerticalTabStrip() {
  // Update visual-only properties after layout has been applied.
  // The vertical tab strip host bounds are handled via ProposedLayout.
  if (!views().vertical_tab_strip_host) {
    return;
  }

  if (!delegate().ShouldShowVerticalTabs()) {
    views().vertical_tab_strip_host->SetBorder(nullptr);
    return;
  }

  gfx::Insets insets;
#if !BUILDFLAG(IS_LINUX)
  // When the bookmark bar is adjacent to the tabstrip, the separator between
  // the bookmark bar and the content area will also be adjacent, instead of
  // above. In order to avoid tabstrip position changes when switching to a
  // different tab, add some spacing as if the separator were above and
  // invisible.
  if (views().top_container_separator &&
      ShouldPushBookmarkBarForVerticalTabs()) {
    insets.set_top(
        views().top_container_separator->GetPreferredSize().height());
  }
#endif  // BUILDFLAG(IS_LINUX)

  views().vertical_tab_strip_host->SetBorder(
      insets.IsEmpty() ? nullptr : views::CreateEmptyBorder(insets));
}

gfx::Insets BraveBrowserViewTabbedLayoutImpl::GetContentsMargins() const {
  if (!delegate().ShouldUseBraveWebViewRoundedCornersForContents()) {
    return {};
  }

  if (delegate().IsFullscreenForTab() || IsContentsAloneInBrowserFullscreen()) {
    return {};
  }

  gfx::Insets margins(kRoundedCornersContentsViewMargin);

  if (!IsContentsAtTopEdge()) {
    margins.set_top(0);
  }

  return margins;
}

gfx::Insets BraveBrowserViewTabbedLayoutImpl::GetInfobarMargins() const {
  if (!delegate().ShouldUseBraveWebViewRoundedCornersForContents()) {
    return {};
  }

  // The infobar floats as its own card with the contents view's margin on every
  // window-facing side. The sidebar and the side panel are laid out below the
  // infobar, so only the vertical tab strip can abut it, and the strip already
  // pads itself from its neighbours.
  gfx::Insets margins(kRoundedCornersContentsViewMargin);
  if (IsVerticalTabStripAtContentsEdge()) {
    if (IsVerticalTabStripLeading()) {
      margins.set_left(0);
    } else {
      margins.set_right(0);
    }
  }

  return margins;
}

gfx::Insets BraveBrowserViewTabbedLayoutImpl::CalculateSidePanelInsets() const {
  // Include the outline thickness so the gap matches the main content's margin.
  constexpr int kEdgeMargin = kRoundedCornersContentsViewMargin +
                              kRoundedCornersContentsOutlineThickness;

  // The panel's outer rect shares the contents container's top edge (see
  // CalculateSideBarLayout()), so it has to reserve whatever top margin the
  // contents reserve, plus the outline it paints inside itself, for the two to
  // line up.
  gfx::Insets insets;
  insets.set_top(GetContentsMargins().top() +
                 kRoundedCornersContentsOutlineThickness);
  insets.set_bottom(kEdgeMargin);

  // When the sidebar control view is visible it stands between the panel and
  // the window edge and already supplies that gap through its buttons'
  // horizontal padding; otherwise the panel faces the window chrome directly
  // and reserves the full margin. The content-facing edge always takes the full
  // margin so that, like upstream, the resize strip has a border gap to lay
  // itself out in; the main content drops its own margin on that side in
  // exchange (see InsetContentsContainerBounds()).
  const int outer_margin = delegate().IsSidebarControlVisible()
                               ? kRoundedCornersContentsOutlineThickness
                               : kEdgeMargin;
  // See IsSidebarLeading() for the polarity rationale. That helper reads the
  // sidebar container view, which need not exist here.
  if (delegate().IsSidebarOnLeft() != base::i18n::IsRTL()) {
    insets.set_left(outer_margin);
    insets.set_right(kEdgeMargin);
  } else {
    insets.set_right(outer_margin);
    insets.set_left(kEdgeMargin);
  }

  return insets;
}

void BraveBrowserViewTabbedLayoutImpl::UpdateSidePanelBorder() {
  if (!views().side_panel) {
    return;
  }

  views().side_panel->UpdateBorderInsets(CalculateSidePanelInsets());
}

bool BraveBrowserViewTabbedLayoutImpl::IsContentsAtTopEdge() const {
  if (delegate().IsInfobarVisible()) {
    return false;
  }
  if (IsParentedToAndVisible(views().focus_mode_title_bar,
                             views().browser_view)) {
    return false;
  }
  // In focus mode the top container is reparented out of the browser view, so
  // the top chrome no longer pushes the contents down. Only treat top UI as
  // occupying the top edge when the top container is still a child of the
  // browser view.
  if (IsParentedTo(views().top_container, views().browser_view)) {
    if (delegate().GetTabStripType() != TabStripType::kNone ||
        delegate().IsToolbarVisible() || delegate().IsBookmarkBarVisible()) {
      return false;
    }
  }

#if BUILDFLAG(IS_MAC)
  // In this mode, top_container is in overlay widget but top_container is
  // positioned above the browser view.
  if (delegate().GetBrowserWindowState() ==
      WindowState::kFullscreenWithToolbar) {
    return false;
  }
#endif
  return true;
}

bool BraveBrowserViewTabbedLayoutImpl::IsVerticalTabStripAtContentsEdge()
    const {
  // A vertical tab strip that reports no width floats above the contents
  // instead of sitting beside it. This is the same test used to decide whether
  // the contents are inset for it.
  return (delegate().ShouldShowVerticalTabs() &&
          views().vertical_tab_strip_host &&
          views().vertical_tab_strip_host->GetPreferredSize().width() != 0) ||
         GetUpstreamVerticalTabStripWidth() != 0;
}

int BraveBrowserViewTabbedLayoutImpl::GetUpstreamVerticalTabStripWidth() const {
  if (delegate().ShouldShowVerticalTabs() ||
      delegate().GetTabStripType() != TabStripType::kVertical ||
      !IsParentedTo(views().vertical_tab_strip_region_view,
                    views().browser_view)) {
    return 0;
  }
  return views().vertical_tab_strip_region_view->GetPreferredSize().width();
}

// Returns the radii for one hosted area, given which of its sides meet
// neighbouring UI rather than the window. A side with UI beyond it is an
// interior edge and takes the smaller border radius; a side that reaches the
// window takes the window-corner radius at the bottom, where the window itself
// is rounded.
gfx::RoundedCornersF BraveBrowserViewTabbedLayoutImpl::AssembleCornerRadii(
    AdjacentUi adjacent_ui) const {
  auto* layout_provider = views::LayoutProvider::Get();
  const float window_corner_radius = layout_provider->GetCornerRadiusMetric(
      ExtendedShapeContextTokens::kRoundedCornersBorderRadiusAtWindowCorner);
  const float border_corner_radius = layout_provider->GetCornerRadiusMetric(
      ExtendedShapeContextTokens::kRoundedCornersBorderRadius);

  const bool at_top_edge = IsContentsAtTopEdge();

  gfx::RoundedCornersF corner_radii(window_corner_radius);
  if (adjacent_ui.left || !at_top_edge) {
    corner_radii.set_upper_left(border_corner_radius);
  }
  if (adjacent_ui.right || !at_top_edge) {
    corner_radii.set_upper_right(border_corner_radius);
  }
  if (adjacent_ui.left) {
    corner_radii.set_lower_left(border_corner_radius);
  }
  if (adjacent_ui.right) {
    corner_radii.set_lower_right(border_corner_radius);
  }

  return corner_radii;
}

// Whether the vertical tab strip and the sidebar/side panel sit beside the
// contents area, on the visual left and right. Shared by both corner radii
// calculations, since neither UI is inside the contents area.
BraveBrowserViewTabbedLayoutImpl::AdjacentUi
BraveBrowserViewTabbedLayoutImpl::GetUiAtContentsEdges() const {
  AdjacentUi adjacent_ui;

  if (IsVerticalTabStripAtContentsEdge()) {
    if (delegate().IsVerticalTabOnRight()) {
      adjacent_ui.right = true;
    } else {
      adjacent_ui.left = true;
    }
  }

  // The sidebar control view and the side panel are separate views sharing the
  // contents' alignment edge. Either one alone puts UI there - in particular
  // the panel can be visible while the control view is hidden.
#if BUILDFLAG(ENABLE_SIDEBAR)
  if (delegate().IsSidebarControlVisible()) {
    if (delegate().IsSidebarOnLeft()) {
      adjacent_ui.left = true;
    } else {
      adjacent_ui.right = true;
    }
  }
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

  if (delegate().IsSidePanelVisible()) {
    // TODO(https://github.com/brave/brave-browser/issues/63224):
    // Use IsSidePanelOnLeft().
    if (delegate().IsSidebarOnLeft()) {
      adjacent_ui.left = true;
    } else {
      adjacent_ui.right = true;
    }
  }

  return adjacent_ui;
}

// There is no window frame to round against in real browser fullscreen - main
// contents fill the physical screen - so when nothing else is on screen either,
// they get the same flat, edge-to-edge treatment as tab fullscreen.
bool BraveBrowserViewTabbedLayoutImpl::IsContentsAloneInBrowserFullscreen()
    const {
  if (!delegate().IsFullscreenForBrowser()) {
    return false;
  }

  // When contents view shows split tabs or web panel, we should have
  // roundings around contents view.
  if (delegate().IsActiveTabSplit() || delegate().IsWebPanelVisible()) {
    return false;
  }

  // Check vertical tabs, side panel or sidebar UI.
  const AdjacentUi adjacent_ui = GetUiAtContentsEdges();
  if (adjacent_ui.left || adjacent_ui.right) {
    return false;
  }

  // `kFullscreen` is the browser-fullscreen state that keeps no top chrome.
  return delegate().GetBrowserWindowState() == WindowState::kFullscreen;
}

gfx::RoundedCornersF
BraveBrowserViewTabbedLayoutImpl::CalculateContentsCornerRadii() const {
  if (!delegate().ShouldUseBraveWebViewRoundedCornersForContents() ||
      delegate().IsFullscreenForTab() || IsContentsAloneInBrowserFullscreen()) {
    return {};
  }

  AdjacentUi adjacent_ui = GetUiAtContentsEdges();

  // An open web panel stands between the contents and whatever is beyond it on
  // the panel's side, so that side is an interior edge for the contents.
  if (delegate().IsWebPanelVisible()) {
    if (delegate().IsWebPanelOnLeft()) {
      adjacent_ui.left = true;
    } else {
      adjacent_ui.right = true;
    }
  }

  return AssembleCornerRadii(adjacent_ui);
}

gfx::RoundedCornersF
BraveBrowserViewTabbedLayoutImpl::CalculateWebPanelCornerRadii() const {
  if (!delegate().ShouldUseBraveWebViewRoundedCornersForContents() ||
      delegate().IsFullscreenForTab()) {
    return {};
  }

  // Deliberately not gated on the panel being visible: these describe the
  // panel's own geometry, and BraveMultiContentsView::SetWebPanelContents()
  // reads them as they stand when showing the panel, before the layout it
  // invalidates can run.
  AdjacentUi adjacent_ui = GetUiAtContentsEdges();

  // The panel's contents-facing side is the one opposite the side it sits on,
  // and the contents are always there.
  if (delegate().IsWebPanelOnLeft()) {
    adjacent_ui.right = true;
  } else {
    adjacent_ui.left = true;
  }

  return AssembleCornerRadii(adjacent_ui);
}

gfx::Insets BraveBrowserViewTabbedLayoutImpl::GetContentsMarginsForTesting()
    const {
  return GetContentsMargins();
}

gfx::Insets BraveBrowserViewTabbedLayoutImpl::GetInfobarMarginsForTesting()
    const {
  return GetInfobarMargins();
}

gfx::Insets
BraveBrowserViewTabbedLayoutImpl::CalculateSidePanelInsetsForTesting() const {
  return CalculateSidePanelInsets();
}

int BraveBrowserViewTabbedLayoutImpl::
    GetUpstreamVerticalTabStripWidthForTesting() const {
  return GetUpstreamVerticalTabStripWidth();
}

gfx::RoundedCornersF
BraveBrowserViewTabbedLayoutImpl::CalculateContentsCornerRadiiForTesting()
    const {
  return CalculateContentsCornerRadii();
}

gfx::RoundedCornersF
BraveBrowserViewTabbedLayoutImpl::CalculateWebPanelCornerRadiiForTesting()
    const {
  return CalculateWebPanelCornerRadii();
}

gfx::RoundedCornersF
BraveBrowserViewTabbedLayoutImpl::CalculateInfobarCornerRadiiForTesting()
    const {
  return CalculateInfobarCornerRadii();
}

bool BraveBrowserViewTabbedLayoutImpl::ShouldPushBookmarkBarForVerticalTabs()
    const {
  CHECK(views().vertical_tab_strip_host)
      << "This method is used only when vertical tab strip host is set";

  // In focus mode, the top container (and the bookmark view within it) has been
  // parented to the top overlay and the bookmark bar does not need to be
  // repositioned.
  if (!IsParentedTo(views().top_container, views().browser_view)) {
    return false;
  }

  // This can happen when bookmarks bar is visible on NTP. In this case
  // we should lay out vertical tab strip next to bookmarks bar so that
  // the tab strip doesn't move when changing the active tab.
  return views().bookmark_bar && !delegate().IsBookmarkBarOnByPref() &&
         delegate().IsBookmarkBarVisible();
}

bool BraveBrowserViewTabbedLayoutImpl::IsSidebarLeading() const {
#if BUILDFLAG(ENABLE_SIDEBAR)
  // In stored coordinates, the leading (lowest-X) edge renders on the visual
  // left in LTR and the visual right in RTL. Flip the pref in RTL so the
  // sidebar always appears on the visual side the user chose.
  return views().sidebar_container->sidebar_on_left() != base::i18n::IsRTL();
#else
  return false;
#endif  // BUILDFLAG(ENABLE_SIDEBAR)
}

bool BraveBrowserViewTabbedLayoutImpl::IsVerticalTabStripLeading() const {
  // See IsSideBarLeading() for the polarity rationale.
  return delegate().IsVerticalTabOnRight() == base::i18n::IsRTL();
}

gfx::Insets
BraveBrowserViewTabbedLayoutImpl::GetInsetsConsideringVerticalTabHost() const {
  // This method is used only when vertical tab strip host is set
  CHECK(views().vertical_tab_strip_host);

  gfx::Insets insets;
  if (IsVerticalTabStripLeading()) {
    insets.set_left(
        views().vertical_tab_strip_host->GetPreferredSize().width());
  } else {
    insets.set_right(
        views().vertical_tab_strip_host->GetPreferredSize().width());
  }

  return insets;
}
