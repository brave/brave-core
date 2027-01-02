/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_FRAME_SPLIT_VIEW_BRAVE_MULTI_CONTENTS_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_FRAME_SPLIT_VIEW_BRAVE_MULTI_CONTENTS_VIEW_H_

#include <optional>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/animation/browser_animation_types.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/rounded_corners_f.h"

namespace sidebar {
FORWARD_DECLARE_TEST(SidebarBrowserWithWebPanelTest, WebPanelTest);
}  // namespace sidebar

class BraveContentsContainerView;
class BrowserAnimationController;

namespace views {
class ResizeArea;
class WebView;
}  // namespace views

class BraveMultiContentsView : public MultiContentsView {
  METADATA_HEADER(BraveMultiContentsView, MultiContentsView)

 public:
  static BraveMultiContentsView* From(MultiContentsView* view);

  BraveMultiContentsView(BrowserView* browser_view,
                         std::unique_ptr<MultiContentsViewDelegate> delegate);
  ~BraveMultiContentsView() override;

  // |animate| asks for the open animation. Only a panel arriving from nothing
  // should animate: when one panel replaces another the strip keeps its width,
  // so a collapse and re-expand would just read as a flicker.
  void SetWebPanelContents(content::WebContents* web_contents,
                           bool animate = false);
  bool IsWebPanelVisible() const;

  void SetWebPanelWidth(int width);
  void SetWebPanelOnLeft(bool left);

  // The panel's visual side, straight from the alignment pref. The layout needs
  // it to decide which of the panel's edges faces the contents.
  bool web_panel_on_left() const { return web_panel_on_left_; }
  void OnWebPanelResize(int resize_amount, bool done_resizing);

  // Starts the close animation and runs |on_finished| when it ends. Returns
  // false without animating when animations are off, in which case the caller
  // must close immediately itself.
  bool StartWebPanelCloseAnimation(base::OnceClosure on_finished);

  // Reverses an in-flight close back to open, keeping the width it reached.
  void CancelWebPanelCloseAnimation();

  // Drops any animation state so the panel snaps to whatever its visibility
  // implies. Must be called by every path that changes the panel without
  // animating, or a persisted mid-motion value would pin the panel at a
  // fraction of its width.
  void ResetWebPanelAnimation();

  void set_web_panel_active(bool active) { is_web_panel_active_ = active; }
  bool is_web_panel_active_for_testing() const { return is_web_panel_active_; }
  views::View* GetWebPanelContentsViewForTesting() const;
  // The panel strip as the layout actually sized it, which during an animation
  // is a fraction of |web_panel_width_|.
  views::View* GetWebPanelContainerForTesting() const;
  int web_panel_width_for_testing() const { return web_panel_width_; }
  views::ResizeArea* web_panel_resize_area_for_testing() const {
    return web_panel_resize_area_;
  }

  // Notifies the multi-contents view that the browser's active content domain
  // display state has changed.
  void OnShowActiveContentsDomainChanged();

  // Applies the corner radii the layout computed: |corner_radii| for the
  // contents area as a whole, distributed across the panes, and
  // |web_panel_corner_radii| for the hosted web panel.
  void UpdateContentsCornerRadii(
      const gfx::RoundedCornersF& corner_radii,
      const gfx::RoundedCornersF& web_panel_corner_radii);

  // MultiContentsView:
  // Give web panel's ContentsContainerView/ContentsWebView if
  // |is_web_panel_active_| is true.
  ContentsContainerView* GetActiveContentsContainerView() const override;
  ContentsWebView* GetActiveContentsView() const override;
  ContentsContainerView* GetContentsContainerViewFor(
      content::WebContents* web_contents) const override;

  // While the returned guard is alive, GetActiveContentsContainerView(),
  // GetActiveContentsView() and GetContentsContainerViewFor() behave as if
  // the web panel weren't active, i.e. they resolve to the real split/single
  // pane instead of the panel. Lets callers that need the non-panel pane
  // reuse the normal accessors.
  base::AutoReset<bool> IgnoreWebPanelActiveForScope();

  // Re-points the visible content pane showing |old_contents| at
  // |new_contents|, and returns whether one was. The web panel's own pane is
  // never touched - SetWebPanelContents() owns that one.
  bool ReplaceDisplayedContents(content::WebContents* old_contents,
                                content::WebContents* new_contents);

  // The non-panel pane.
  ContentsWebView* GetMainContentsView();

  // Makes the split's other pane the main one. SidebarWebPanelController
  // calls this when the main slot's tab is closing while the panel's tab
  // is active, so nothing else reassigns the surviving half first.
  void SwapMainContentsSlot();

 private:
  friend class BraveMultiContentsViewTest;
  friend class SplitViewBrowserTest;
  friend class SpeedReaderWithSplitViewBrowserTest;
  FRIEND_TEST_ALL_PREFIXES(SplitViewBrowserTest, BraveMultiContentsViewTest);
  FRIEND_TEST_ALL_PREFIXES(sidebar::SidebarBrowserWithWebPanelTest,
                           WebPanelTest);

  // Returns |corner_radii| with the corners that meet the split divider
  // replaced by the smaller border radius. Which corners those are depends on
  // |layout|: the divider is vertical for kSideBySide and horizontal for
  // kStacked.
  static gfx::RoundedCornersF GetSplitContentsCornerRadii(
      const gfx::RoundedCornersF& corner_radii,
      split_tabs::SplitTabLayout layout,
      bool is_first,
      bool is_last);

  // MultiContentsView:
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& size_bounds) const override;
  void ResetResizeArea() override;
  void UpdateContentsBorderAndOverlay() override;
  void OnWebContentsFocused(views::WebView* web_view) override;
  void ExecuteOnEachVisibleContentsView(
      base::RepeatingCallback<void(ContentsWebView*)> callback) override;

  // Creates the web panel's container on first use.
  void UseContentsContainerViewForWebPanel();

  // Lets the browser view re-evaluate the UI that depends on whether a web
  // panel is open. Wired as the panel container's visibility-changed callback.
  void OnWebPanelVisibilityChanged();

  int GetWebPanelWidth() const;
  int GetWebPanelResizeAreaWidth() const;

  BrowserAnimationController* GetAnimationController() const;

  // Fraction of the panel's target width that is currently on screen.
  double GetWebPanelAnimationValue() const;

  bool ShouldAnimateWebPanel() const;

  void OnWebPanelAnimationProgressed(
      const BrowserAnimationController* controller,
      BrowserAnimationUpdate status);

  // True when the web panel occupies the leading (lowest-X) edge in stored
  // coordinates. Views mirrors stored bounds on paint, so the leading edge
  // renders on the visual right in RTL; flipping the pref here keeps the panel
  // on the visual side the user chose. Matches
  // BraveBrowserViewTabbedLayoutImpl::IsSidebarLeading().
  bool IsWebPanelLeading() const;

  int ClampWebPanelWidth(int requested_width, int host_width) const;

  std::vector<ContentsContainerView*> contents_container_views_for_testing()
      const {
    return std::vector<ContentsContainerView*>(
        contents_container_views_.begin(), contents_container_views_.end());
  }

  int web_panel_width_ = 0;

  // The visual side, straight from the alignment pref. See IsWebPanelLeading().
  bool web_panel_on_left_ = false;
  std::optional<int> web_panel_width_on_resize_start_;

  // true when web panel is activated.
  bool is_web_panel_active_ = false;

  // Set by IgnoreWebPanelActiveForScope() to make the active-view accessors
  // ignore |is_web_panel_active_| for the duration of the scope.
  bool ignore_web_panel_active_ = false;

  // Set while ReplaceDisplayedContents() re-attaches a pane, so the focus
  // change that causes isn't turned into a tab activation.
  bool suppress_focus_activation_ = false;

  raw_ptr<BraveContentsContainerView> contents_container_view_for_web_panel_ =
      nullptr;
  raw_ptr<views::ResizeArea> web_panel_resize_area_ = nullptr;
  base::CallbackListSubscription web_panel_visible_subscription_;

  // Set while the animation controller is notifying us that a motion ended, so
  // the work that notification triggers does not call back into the
  // controller. See ResetWebPanelAnimation().
  bool in_web_panel_animation_notification_ = false;
  base::OnceClosure web_panel_close_animation_finished_;
  base::CallbackListSubscription web_panel_animation_subscription_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_FRAME_SPLIT_VIEW_BRAVE_MULTI_CONTENTS_VIEW_H_
