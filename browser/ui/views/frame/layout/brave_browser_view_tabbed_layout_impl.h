/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_FRAME_LAYOUT_BRAVE_BROWSER_VIEW_TABBED_LAYOUT_IMPL_H_
#define BRAVE_BROWSER_UI_VIEWS_FRAME_LAYOUT_BRAVE_BROWSER_VIEW_TABBED_LAYOUT_IMPL_H_

#include <memory>
#include <optional>

#include "chrome/browser/ui/views/frame/layout/browser_view_layout_params.h"
#include "chrome/browser/ui/views/frame/layout/browser_view_tabbed_layout_impl.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"

// Provides a specialized layout implementation for Brave tabbed browsers
// using the new layout architecture (BrowserViewTabbedLayoutImpl).
// This class extends BrowserViewTabbedLayoutImpl with Brave-specific features
// such as vertical tabs, sidebar, and custom content margins.
class BraveBrowserViewTabbedLayoutImpl : public BrowserViewTabbedLayoutImpl {
 public:
  BraveBrowserViewTabbedLayoutImpl(
      std::unique_ptr<BrowserViewLayoutDelegate> delegate,
      BrowserViewLayoutViews views);
  ~BraveBrowserViewTabbedLayoutImpl() override;

  // Pure geometry helpers used by CalculateSideBarLayout. Exposed as public
  // static so tests can call them directly without special access.
  //
  // All bounds are in stored (pre-paint-mirroring) coordinates, following the
  // upstream convention: `leading` means the lowest-X edge, which renders on
  // the visual right in RTL.
  //
  // Returns the bounds for the sidebar control view given its leading edge,
  // width, the outer (browser-edge) limits already inset for any vertical tab
  // on the same side, and the vertical extents of the contents area.
  static gfx::Rect ComputeSidebarBounds(bool sidebar_leading,
                                        int sidebar_width,
                                        int outer_left,
                                        int outer_right,
                                        int y,
                                        int height);
  // Returns the adjusted bounds for an upstream side panel so that it sits
  // between the contents area and the sidebar control view.  The upstream panel
  // animates its open/close slide against the browser edge; this translates the
  // whole slide by a constant offset so it instead plays out against the inner
  // edge of |sidebar_bounds|, ending flush with the sidebar at full open.
  // |visual_client_area| is the upstream anchor rect (the same one used to
  // compute |panel_bounds|), needed to derive that offset.
  static gfx::Rect ComputeAdjustedPanelBounds(
      bool sidebar_leading,
      const gfx::Rect& sidebar_bounds,
      const gfx::Rect& panel_bounds,
      const gfx::Rect& visual_client_area);
  // Returns the adjusted infobar bounds, resetting the horizontal span to that
  // of |visual_client_area| (undoing the narrowing and, for a leading panel,
  // the rightward shift that upstream applies when a side panel is open) and
  // then insetting by |vtab_insets| when vertical tabs are visible.
  static gfx::Rect ComputeAdjustedInfobarBounds(
      const gfx::Rect& current_bounds,
      const gfx::Rect& visual_client_area,
      std::optional<gfx::Insets> vtab_insets);

  // BrowserViewTabbedLayoutImpl overrides:
  gfx::Size GetMinimumSize(const views::View* host) const override;
  ProposedLayout CalculateProposedLayout(
      const BrowserLayoutParams& params) const override;
  gfx::Rect CalculateTopContainerLayout(ProposedLayout& layout,
                                        BrowserLayoutParams params,
                                        bool needs_exclusion) const override;
  void ConfigureTopContainerBackground(
      const BrowserLayoutParams& params,
      CustomCornersBackground* background) override;
  void DoPreLayoutComputations(const BrowserLayoutParams& params) override;
  void DoPostLayoutVisualAdjustments(
      const BrowserLayoutParams& params) override;
  // SeparatorInfo is the upstream's private nested type. Friend access (added
  // via the chromium_src .h shadow) lets this subclass name it here; the body
  // of the override lives in
  // chromium_src/.../browser_view_tabbed_layout_impl.cc where the struct
  // definition is visible from the included upstream .cc.
  SeparatorInfo CalculateSeparatorInfo() const override;

  // Test-only accessors that expose individual SeparatorInfo bools without
  // requiring the caller to see the upstream's private struct definition.
  // Implemented alongside CalculateSeparatorInfo() in the chromium_src shadow.
  bool GetTopContainerSeparatorForTesting() const;
  bool GetMultiContentsSeparatorForTesting() const;
  bool GetShadowBoxForTesting() const;

  // Test-only accessor for GetContentsMargins(), which is private and
  // non-virtual.
  gfx::Insets GetContentsMarginsForTesting() const;

  // Test-only accessor for GetInfobarMargins(), which is private.
  gfx::Insets GetInfobarMarginsForTesting() const;

  // Test-only accessor for CalculateSidePanelInsets(), which is private.
  gfx::Insets CalculateSidePanelInsetsForTesting() const;

  // Test-only accessor for GetUpstreamVerticalTabStripWidth(), which is
  // private.
  int GetUpstreamVerticalTabStripWidthForTesting() const;

  // Test-only accessors for CalculateContentsCornerRadii() and
  // CalculateWebPanelCornerRadii(), which are private.
  gfx::RoundedCornersF CalculateContentsCornerRadiiForTesting() const;
  gfx::RoundedCornersF CalculateWebPanelCornerRadiiForTesting() const;

  // Test-only accessor for CalculateInfobarCornerRadii(), which is private.
  gfx::RoundedCornersF CalculateInfobarCornerRadiiForTesting() const;

  // Populates `layout_data_` with the given window state (and a zero side
  // panel width) so `CalculateSeparatorInfo()` can be exercised without
  // running a full layout pass. Implemented alongside CalculateSeparatorInfo()
  // in the chromium_src shadow.
  void SetWindowStateForTesting(
      BrowserViewLayoutDelegate::WindowState window_state);

 private:
  void CalculateBraveVerticalTabStripLayout(
      ProposedLayout& layout,
      const BrowserLayoutParams& params) const;
  void CalculateSideBarLayout(ProposedLayout& layout,
                              const BrowserLayoutParams& params) const;
  void InsetContentsContainerBounds(ProposedLayout& layout) const;
  void MoveUpstreamVerticalTabStripToTrailingSide(
      ProposedLayout& layout,
      const BrowserLayoutParams& params) const;

  void AdjustInfobarLayout(ProposedLayout& layout,
                           const BrowserLayoutParams params) const;

  void UpdateInsetsForVerticalTabStrip();
  void UpdateVerticalTabStripCorners(const BrowserLayoutParams& params);

  gfx::Insets GetContentsMargins() const;

  // Returns the margins that float the infobar as its own card when rounded
  // corners are in use, and no margins otherwise. Zero on the side a vertical
  // tab strip abuts, as the strip pads itself from its neighbours.
  gfx::Insets GetInfobarMargins() const;

  // Returns the border insets for the side panel: the margin its resize strip
  // gets on the content-facing edge, and matching margins on the remaining
  // edges for its 1px outline to sit in. The panel folds its own header height
  // into these itself (see SidePanel::UpdateBorderInsets() in
  // chromium_src/chrome/browser/ui/views/side_panel/side_panel.cc) -- the
  // layout has no need to know the header exists.
  gfx::Insets CalculateSidePanelInsets() const;

  // Hands the side panel the insets from CalculateSidePanelInsets().
  void UpdateSidePanelBorder();

  // Whether the contents area reaches the top edge of the window, which happens
  // when nothing above it (tab strip, toolbar, bookmark bar, infobar, focus
  // mode title bar) is laid out within the browser view.
  bool IsContentsAtTopEdge() const;

  // Whether the vertical tab strip / sidebar UI sits beside the contents area
  // rather than floating above it or being hidden.
  bool IsVerticalTabStripAtContentsEdge() const;

  // Returns the width reserved for upstream's vertical tab strip, or 0 when it
  // isn't laid out beside the contents (e.g. Brave's own vertical tabs are in
  // use, or the strip is hidden). The strip's side is
  // `IsVerticalTabStripLeading()`.
  int GetUpstreamVerticalTabStripWidth() const;

  // Which visual sides of a hosted area have other UI beyond them, rather than
  // the window frame.
  struct AdjacentUi {
    bool left = false;
    bool right = false;
  };

  // The UI laid out beside the contents area: the vertical tab strip and the
  // sidebar / side panel. Neither is inside the contents area, so both corner
  // radii calculations start from this.
  AdjacentUi GetUiAtContentsEdges() const;

  // Whether browser-initiated fullscreen is showing nothing but a single
  // contents view, leaving no window frame for it to round against.
  bool IsContentsAloneInBrowserFullscreen() const;

  // Builds the radii for one hosted area. A side with UI beyond it is an
  // interior edge and uses the smaller border radius; one reaching the window
  // frame follows the window's corner.
  gfx::RoundedCornersF AssembleCornerRadii(AdjacentUi adjacent_ui) const;

  // Returns the corner radii for the contents area, and for the web panel
  // hosted beside it. Empty when the contents should not be rounded at all.
  // The web panel's are computed whether or not it is currently visible.
  gfx::RoundedCornersF CalculateContentsCornerRadii() const;
  gfx::RoundedCornersF CalculateWebPanelCornerRadii() const;

  bool ShouldPushBookmarkBarForVerticalTabs() const;
  gfx::Insets GetInsetsConsideringVerticalTabHost() const;

  // Returns the corner radii of the infobars inside the infobar container's
  // rounded-corners outline border (the border itself is rounded by its own
  // thickness more).
  gfx::RoundedCornersF CalculateInfobarCornerRadii() const;

  // Whether the sidebar / vertical tab strip occupies the leading (lowest-X)
  // edge in stored coordinates. As stored bounds are paint-mirrored in RTL,
  // these flip the user's alignment pref so the visual side always matches
  // the pref. This is the same conversion upstream does for its side panel
  // (`side_panel_leading` in BrowserViewTabbedLayoutImpl).
  bool IsSidebarLeading() const;
  bool IsVerticalTabStripLeading() const;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_FRAME_LAYOUT_BRAVE_BROWSER_VIEW_TABBED_LAYOUT_IMPL_H_
