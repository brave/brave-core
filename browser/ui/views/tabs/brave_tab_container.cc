/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/brave_tab_container.h"

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <optional>
#include <utility>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/check_op.h"
#include "base/containers/flat_map.h"
#include "base/containers/map_util.h"
#include "base/debug/stack_trace.h"
#include "base/feature_list.h"
#include "base/notimplemented.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/browser/resources/tab_strip/grit/tab_strip_resources.h"
#include "brave/browser/ui/color/brave_color_id.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/browser/ui/views/tabs/brave_tab_group_header.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip_layout_helper.h"
#include "brave/ui/color/nala/nala_color_id.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_style.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/tabs/tab_container.h"
#include "chrome/browser/ui/views/tabs/tab_group_highlight.h"
#include "chrome/browser/ui/views/tabs/tab_group_views.h"
#include "chrome/browser/ui/views/tabs/tab_strip_layout_helper.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/split_tab_data.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/color/color_id.h"
#include "ui/compositor/paint_recorder.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/skbitmap_operations.h"
#include "ui/views/background.h"
#include "ui/views/style/platform_style.h"
#include "ui/views/view_utils.h"

using BrowserRootView::DropIndex::GroupInclusion::kDontIncludeInGroup;
using BrowserRootView::DropIndex::GroupInclusion::kIncludeInGroup;
using BrowserRootView::DropIndex::RelativeToIndex::kInsertBeforeIndex;
using BrowserRootView::DropIndex::RelativeToIndex::kReplaceIndex;

namespace {

// Calculates the scroll offset for horizontal tabs from both horizontal and
// vertical scroll events. Prioritizes horizontal scroll, falls back to
// vertical scroll.
template <class EventType>
int CalculateScrollOffset(const EventType& event,
                          views::LayoutOrientation scroll_direction) {
  if (scroll_direction == views::LayoutOrientation::kHorizontal &&
      event.x_offset() != 0) {
    return event.x_offset();
  }

  return event.y_offset();
}

}  // namespace

BraveTabContainer::BraveTabContainer(
    TabContainerController& controller,
    TabHoverCardController* hover_card_controller,
    TabDragPositioningDelegateBase* drag_position_delegate,
    TabSlotController& tab_slot_controller)
    : TabContainer(controller,
                   hover_card_controller,
                   drag_position_delegate,
                   tab_slot_controller),
      drag_context_(drag_position_delegate->GetContext()),
      tab_style_(TabStyle::Get()),
      controller_(controller) {
  auto* browser = tab_slot_controller_->GetBrowserWindowInterface();
  if (!browser) {
    CHECK_IS_TEST();
    return;
  }

  PrefService* prefs = browser->GetProfile()->GetPrefs();
  if (base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    scrollable_horizontal_tab_strip_.Init(
        brave_tabs::kScrollableHorizontalTabStrip, prefs,
        base::BindRepeating(
            &BraveTabContainer::OnScrollableHorizontalTabStripPrefChanged,
            base::Unretained(this)));
  }

  if (!VerticalTabController::From(browser)->SupportsBraveVerticalTabs()) {
    return;
  }

  show_vertical_tabs_.Init(
      prefs::kBraveVerticalTabsEnabled, prefs,
      base::BindRepeating(&BraveTabContainer::UpdateLayoutOrientation,
                          base::Unretained(this)));
  if (base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    tree_tabs_enabled_.Init(
        brave_tabs::kTreeTabsEnabled, prefs,
        base::BindRepeating(&BraveTabContainer::OnTreeTabsEnabledChanged,
                            base::Unretained(this)));
  }
  should_show_scroll_bar_.Init(
      prefs::kVerticalTabsShowScrollbar, prefs,
      base::BindRepeating(&BraveTabContainer::UpdateScrollBarVisibility,
                          base::Unretained(this)));
  floating_mode_pref_.Init(
      prefs::kVerticalTabsFloatingEnabled, prefs,
      base::BindRepeating(&BraveTabContainer::UpdateScrollBarVisibility,
                          base::Unretained(this)));

  // Create separator view between pinned and unpinned tabs
  separator_ = AddChildView(std::make_unique<views::View>());
  separator_->SetBackground(
      views::CreateSolidBackground(kColorBraveVerticalTabSeparator));

  // Create scroll bar
  scroll_bar_ = AddChildView(views::PlatformStyle::CreateScrollBar(
      views::ScrollBar::Orientation::kVertical));
  scroll_bar_->set_controller(this);

  UpdateLayoutOrientation();
  if (base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    OnTreeTabsEnabledChanged();
  }
}

BraveTabContainer::~BraveTabContainer() {
  // When the last tab is closed and tab strip is being destructed, the
  // animation for the last removed tab could have been scheduled but not
  // finished yet. In this case, stop the animation before checking if all
  // closed tabs were cleaned up from OnTabCloseAnimationCompleted().
  CancelAnimation();
  DCHECK(closing_tabs_.empty()) << "There are dangling closed tabs.";
  // Note: |layout_locked_| may still be true here. The unlock closure
  // returned by LockLayout() is bound to a weak pointer, so a lock that
  // outlives this object is benign (e.g. the window is closed while a
  // session-restore insert batch holds the lock).
}

base::OnceClosure BraveTabContainer::LockLayout() {
  DCHECK(!layout_locked_) << "LockLayout() doesn't allow reentrance";
  layout_locked_ = true;
  // Bind weakly: during session restore the closure is posted to the task
  // queue, and the window (with this container) can be closed before it runs.
  return base::BindOnce(&BraveTabContainer::OnUnlockLayout,
                        weak_factory_.GetWeakPtr());
}

bool BraveTabContainer::ShouldShowVerticalTabs() const {
  auto* vtc = VerticalTabController::From(
      tab_slot_controller_->GetBrowserWindowInterface());
  return vtc && vtc->ShouldShowBraveVerticalTabs();
}

void BraveTabContainer::SetVerticalTabStripRegionView(
    BraveVerticalTabStripRegionView* region_view) {
  vertical_tab_strip_region_view_ = region_view;
}

views::ScrollView::ScrollBarMode BraveTabContainer::GetScrollBarMode() const {
  if (!ShouldShowVerticalTabs()) {
    return views::ScrollView::ScrollBarMode::kDisabled;
  }

  if (!*should_show_scroll_bar_) {
    return views::ScrollView::ScrollBarMode::kHiddenButEnabled;
  }

  // Even when the scroll bar pref is on, don't show it while the vertical
  // tab strip is collapsed to a floating mode. It's because when a user tries
  // to grab the scrollbar, vertical tab will be expanded so showing scroll bar
  // has no point.
  auto* vtc = VerticalTabController::From(
      tab_slot_controller_->GetBrowserWindowInterface());
  if (vtc && vtc->IsFloatingVerticalTabsEnabled() &&
      vertical_tab_strip_region_view_ &&
      vertical_tab_strip_region_view_->state() ==
          BraveVerticalTabStripRegionView::State::kCollapsed) {
    return views::ScrollView::ScrollBarMode::kHiddenButEnabled;
  }

  return views::ScrollView::ScrollBarMode::kEnabled;
}

int BraveTabContainer::GetScrollBarReservedWidth() const {
  if (!scroll_bar_ || !scroll_bar_->GetVisible() ||
      scroll_bar_->OverlapsContent()) {
    return 0;
  }
  return scroll_bar_->GetThickness();
}

gfx::Size BraveTabContainer::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  // Note that we check this before checking currently we're in vertical tab
  // strip mode. We might be in the middle of changing orientation.
  if (layout_locked_) {
    return {};
  }

  if (!ShouldShowVerticalTabs()) {
    if (IsHorizontalScrollableTabStripEnabled()) {
      // Scrolled tab bounds cannot determine the viewport's preferred width.
      // In particular, animation bounds already include the scroll offset.
      return gfx::Size(override_available_width_for_tabs_.value_or(
                           layout_helper_->CalculatePreferredWidth()),
                       GetLayoutConstant(LayoutConstant::kTabStripHeight));
    }
    return TabContainer::CalculatePreferredSize(available_size);
  }

  const int tab_count = tabs_view_model_.view_size();
  int height = 0;
  if (bounds_animator_.IsAnimating() && tab_count &&
      !static_cast<TabDragContext*>(drag_context_.get())
           ->GetDragController()
           ->IsActive()) {
    // When removing a tab in the middle of tabs, the last tab's current bottom
    // could be greater than ideal bounds bottom.
    height = tabs_view_model_.view_at(tab_count - 1)->bounds().bottom();
  }

  if (!closing_tabs_.empty()) {
    // When closing trailing tabs, the last tab's current bottom could be
    // greater than ideal bounds bottom. Note that closing tabs are not in
    // tabs_view_model_ so we have to check again here.
    for (Tab* tab : closing_tabs_) {
      height = std::max(height, tab->bounds().bottom());
    }
  }

  const auto [slots_bounds, layout_domain] =
      layout_helper_->CalculateIdealBounds(
          available_width_callback_.is_null()
              ? std::nullopt
              : std::optional<int>(available_width_callback_.Run()));
  height =
      std::max(height, slots_bounds.empty() ? 0 : slots_bounds.back().bottom());

  if (tab_count) {
    height += tabs::kMarginForVerticalTabContainers;
  }

  // Passed |true| but it doesn't have any meaning becuase we always use same
  // width.
  return gfx::Size(tab_style_->GetStandardWidth(/*is_split*/ true), height);
}

void BraveTabContainer::UpdateClosingModeOnRemovedTab(int model_index,
                                                      bool was_active) {
  // Don't shrink vertical tab strip's width
  if (ShouldShowVerticalTabs()) {
    return;
  }

  TabContainer::UpdateClosingModeOnRemovedTab(model_index, was_active);
}

gfx::Rect BraveTabContainer::GetTargetBoundsForClosingTab(
    Tab* tab,
    int former_model_index) const {
  if (!ShouldShowVerticalTabs()) {
    return TabContainer::GetTargetBoundsForClosingTab(tab, former_model_index);
  }

  gfx::Rect target_bounds = tab->bounds();
  if (tab->data().pinned) {
    target_bounds.set_width(0);
  } else {
    target_bounds.set_y(
        (former_model_index > 0)
            ? tabs_view_model_.ideal_bounds(former_model_index - 1).bottom()
            : 0);
    target_bounds.set_height(0);
  }
  return target_bounds;
}

void BraveTabContainer::EnterTabClosingMode(std::optional<int> override_width,
                                            CloseTabSource source) {
  // Don't shrink vertical tab strip's width
  if (ShouldShowVerticalTabs()) {
    return;
  }

  TabContainer::EnterTabClosingMode(override_width, source);
}

bool BraveTabContainer::ShouldTabBeVisible(const Tab* tab) const {
  auto scroll_direction = GetScrollDirection();
  if (scroll_direction == views::LayoutOrientation::kVertical) {
    // Dragging or detached tabs should always be visible regardless of pinned
    // state.
    if (tab->dragging() || tab->detached()) {
      return true;
    }

    // Handle pinned tabs in vertical tabs mode - pinned tabs should always be
    // visible
    if (IsPinned(tab)) {
      return true;
    }

    // Handle unpinned tabs in vertical tabs mode. Only show tabs that
    // intersect the viewport: tabs scrolled up under the pinned tab area and
    // tabs scrolled down below the container bottom are hidden. Ideal bounds
    // already include the current scroll offset (see UpdateIdealBounds), so
    // comparing against [pinned area bottom, height()] tests viewport
    // intersection.
    if (auto tab_index = GetTabIndex(tab)) {
      const auto& ideal_bounds = tabs_view_model_.ideal_bounds(*tab_index);
      const int pinned_tabs_area_bottom =
          visibility_pass_cache_
              ? visibility_pass_cache_->pinned_tabs_area_bottom
              : GetPinnedTabsAreaBottom();
      if (ideal_bounds.bottom() <= pinned_tabs_area_bottom) {
        return false;
      }
      return ideal_bounds.y() < height();
    }
  } else if (scroll_direction == views::LayoutOrientation::kHorizontal) {
    if (tab->data().pinned || tab->dragging()) {
      return TabContainer::ShouldTabBeVisible(tab);
    }

    if (auto tab_index = GetTabIndex(tab)) {
      // Show unpinned tabs only if they are within unpinned tab area.
      // If tabs are fully occluded by pinned tabs area, we should hide the
      // tabs.
      const int pinned_tabs_area_boundary =
          visibility_pass_cache_
              ? visibility_pass_cache_->pinned_tabs_area_boundary
              : GetPinnedTabsAreaBoundary();
      return tabs_view_model_.ideal_bounds(*tab_index).right() >
             pinned_tabs_area_boundary;
    }
  }

  return TabContainer::ShouldTabBeVisible(tab);
}

std::vector<Tab*> BraveTabContainer::AddTabs(
    std::vector<TabInsertionParams> tabs_params) {
  // Session restore inserts tabs one batch after another, and every insert
  // triggers a full O(tab count) strip layout. Lock the layout for the rest
  // of the current task batch and post the unlock closure, so all inserts
  // that pile up in the task queue are laid out in a single pass.
  if (GetScrollDirection() && !layout_locked_ && IsSessionRestoreInProgress()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                             LockLayout());
  }

  std::vector<Tab*> added_tabs = TabContainer::AddTabs(std::move(tabs_params));
  // Session restore inserts many background tabs back-to-back; scrolling to
  // each one forces an extra full strip relayout per insert. The active tab
  // is scrolled into view on activation anyway (see SetActiveTab).
  if (GetScrollDirection() && !layout_locked_ &&
      !IsSessionRestoreInProgress() && !added_tabs.empty()) {
    // TabContainer::AddTabs() may only post its AnimateToIdealBounds() pass,
    // so the new tabs have no ideal bounds to scroll to yet.
    UpdateIdealBounds();
    for (Tab* const tab : added_tabs) {
      ScrollTabToBeVisible(tab);
    }
  }
  return added_tabs;
}

bool BraveTabContainer::IsSessionRestoreInProgress() const {
  auto* browser = tab_slot_controller_->GetBrowserWindowInterface();
  return browser && SessionRestore::IsRestoring(browser->GetProfile());
}

void BraveTabContainer::StartInsertTabAnimation(int model_index) {
  // Note that we check this before checking currently we're in vertical tab
  // strip mode. We might be in the middle of changing orientation.
  if (layout_locked_) {
    return;
  }

  if (!ShouldShowVerticalTabs()) {
    TabContainer::StartInsertTabAnimation(model_index);
    return;
  }

  ExitTabClosingMode();

  auto* new_tab = GetTabAtModelIndex(model_index);
  gfx::Rect bounds = new_tab->bounds();
  bounds.set_height(tabs::kVerticalTabHeight);
  const auto tab_width = IsPinned(new_tab) ? tabs::kVerticalTabMinWidth
                                           : tab_style_->GetStandardWidth(true);
  bounds.set_width(tab_width);
  bounds.set_x(-tab_width);
  // TabContainer::AddTabs() animates to the ideal bounds once for all the tabs
  // it inserts, so a tab inserted just before this one in the same batch has
  // its starting bounds only, not ideal ones.
  bounds.set_y((model_index > 0)
                   ? GetTabAtModelIndex(model_index - 1)->bounds().bottom()
                   : 0);
  GetTabAtModelIndex(model_index)->SetBoundsRect(bounds);
}

void BraveTabContainer::RemoveTab(int index, bool was_active) {
  if (ShouldShowVerticalTabs()) {
    closing_tabs_.insert(tabs_view_model_.view_at(index));
  }

  TabContainer::RemoveTab(index, was_active);
  ClampScrollOffset();
  UpdatePinnedUnpinnedSeparator();
}

void BraveTabContainer::OnTabCloseAnimationCompleted(Tab* tab) {
  if (ShouldShowVerticalTabs()) {
    closing_tabs_.erase(tab);
  }

  TabContainer::OnTabCloseAnimationCompleted(tab);

  // we might have to hide this container entirely
  if (!tabs_view_model_.view_size()) {
    PreferredSizeChanged();
  }
}

void BraveTabContainer::UpdateLayoutOrientation() {
  bool enabled = ShouldShowVerticalTabs();
  layout_helper_->set_use_vertical_tabs(enabled);
  layout_helper_->set_tab_strip(
      static_cast<TabStrip*>(base::to_address(tab_slot_controller_)));

  // Tab could have different insets per orientation(ex, split tabs).
  const int tab_count = GetTabCount();
  for (int i = 0; i < tab_count; ++i) {
    GetTabAtModelIndex(i)->UpdateInsets();
  }

  if (enabled) {
    scroll_offset_ = 0;
  } else {
    // Resets clip paths of tabs and group views.
    for (int i = layout_helper_->GetPinnedTabCount(); i < GetTabCount(); ++i) {
      UpdateClipPathForChildren(GetTabAtModelIndex(i), 0);
    }

    for (auto& [_, group_views] : group_views_) {
      for (auto* view : std::initializer_list<views::View*>{
               group_views->header(), group_views->underline(),
               group_views->highlight(), group_views->drag_underline()}) {
        UpdateClipPathForChildren(view, 0);
      }
    }
  }

  // As the tab style varies per orientation, we should update all tabs' style.
  for (int i = 0; i < GetTabCount(); ++i) {
    views::AsViewClass<BraveTab>(GetTabAtModelIndex(i))->UpdateTabStyle();
  }

  UpdateScrollBarVisibility();

  InvalidateLayout();
}

void BraveTabContainer::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  if (!GetScrollDirection()) {
    TabContainer::OnBoundsChanged(previous_bounds);
    return;
  }

  ClampScrollOffset();

  TabContainer::OnBoundsChanged(previous_bounds);
}

void BraveTabContainer::PaintBoundingBoxForSplitTabs(gfx::Canvas& canvas) {
  auto* tab_strip_model =
      tab_slot_controller_->GetBrowserWindowInterface()->GetTabStripModel();
  // Cache unique ids to avoid paiting same split tab twice.
  base::flat_set<split_tabs::SplitTabId> split_tab_ids;
  for (int i = 0; i < GetTabCount(); ++i) {
    Tab* tab = GetTabAtModelIndex(i);
    if (!tab->split().has_value()) {
      continue;
    }
    if (!tab_strip_model->ContainsSplit(*tab->split())) {
      // This can happen when detaching split tabs to a new window.
      continue;
    }
    auto tabs = tab_strip_model->GetSplitData(*tab->split())->ListTabs();
    if (tabs.empty()) {
      continue;
    }
    split_tab_ids.insert(*tab->split());
  }

  for (const auto& id : split_tab_ids) {
    auto tabs = tab_strip_model->GetSplitData(id)->ListTabs();
    CHECK(tabs.size() == 2);
    PaintBoundingBoxForSplitTab(canvas,
                                {tab_strip_model->GetIndexOfTab(tabs[0]),
                                 tab_strip_model->GetIndexOfTab(tabs[1])});
  }
}

void BraveTabContainer::PaintBoundingBoxForSplitTab(
    gfx::Canvas& canvas,
    const std::vector<int>& indices) {
  CHECK(indices.size() == 2);

  gfx::Rect bounding_rects;
  auto* tab1 = GetTabAtModelIndex(indices[0]);
  auto* tab2 = GetTabAtModelIndex(indices[1]);

  const bool is_vertical_tab = ShouldShowVerticalTabs();

  gfx::ScopedCanvas scoped_canvas(&canvas);
  if (is_vertical_tab && !tab1->data().pinned) {
    // We assume paired split tabs are both unpinned or both pinned.
    CHECK(!tab2->data().pinned);
    // clip canvas to avoid painting split tab bounding box in pinned tabs area
    const auto pinned_tabs_area_bottom = GetPinnedTabsAreaBottom();
    canvas.ClipRect(gfx::Rect(0, pinned_tabs_area_bottom, size().width(),
                              size().height() - pinned_tabs_area_bottom));
  }

  for (auto tab : {tab1, tab2}) {
    bounding_rects.Union(tab->bounds());
  }

  if (!is_vertical_tab) {
    // In order to make margin between the bounding box and tab strip.
    constexpr int vertical_margin =
        tabs::kHorizontalSplitViewTileVerticalMargin;
    bounding_rects.Inset(
        gfx::Insets::VH(vertical_margin, tabs::GetHorizontalTabInset()));
  }

  const float corner_radius =
      tabs::GetSplitViewTileCornerRadius(*tab1, is_vertical_tab);

  auto* cp = GetColorProvider();
  DCHECK(cp);

  cc::PaintFlags flags;
  flags.setColor(cp->GetColor(
      is_vertical_tab ? kColorBraveSplitViewTileBackgroundVertical
                      : kColorBraveSplitViewTileBackgroundHorizontal));

  canvas.DrawRoundRect(bounding_rects, corner_radius, flags);

  bounding_rects.Outset(1);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setColor(cp->GetColor(kColorBraveSplitViewTileBackgroundBorder));
  canvas.DrawRoundRect(bounding_rects, corner_radius, flags);
}

void BraveTabContainer::OnUnlockLayout() {
  if (IsSessionRestoreInProgress()) {
    // Session restore for this profile is still (or again) in progress by
    // the time this deferred task runs (e.g. during the profile chooser
    // startup flow). Wait for it to finish rather than unlocking early.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&BraveTabContainer::OnUnlockLayout,
                                  weak_factory_.GetWeakPtr()));
    return;
  }

  layout_locked_ = false;

  InvalidateIdealBounds();
  PreferredSizeChanged();
  CompleteAnimationAndLayout();

  // SetActiveTab() skipped scrolling while the layout was locked.
  if (GetScrollDirection()) {
    if (auto active_index = controller_->GetActiveIndex();
        active_index && controller_->IsValidModelIndex(*active_index)) {
      ScrollTabToBeVisible(GetTabAtModelIndex(*active_index));
    }
  }
}

void BraveTabContainer::CompleteAnimationAndLayout() {
  // Note that we check this before checking currently we're in vertical tab
  // strip mode. We might be in the middle of changing orientation.
  if (layout_locked_) {
    return;
  }

  if (GetScrollDirection()) {
    last_layout_size_ = size();
  }

  TabContainer::CompleteAnimationAndLayout();

  UpdateClipPathForSlotViews();
  SetTabSlotVisibility();
  UpdatePinnedUnpinnedSeparator();
}

void BraveTabContainer::PaintChildren(const views::PaintInfo& paint_info) {
  auto* tab_strip =
      static_cast<TabStrip*>(base::to_address(tab_slot_controller_));
  if (!tab_strip->controller() || !tab_strip->GetBrowserWindowInterface()) {
    CHECK_IS_TEST();
    return;
  }

  {
    ui::PaintRecorder recorder(paint_info.context(),
                               paint_info.paint_recording_size(),
                               paint_info.paint_recording_scale_x(),
                               paint_info.paint_recording_scale_y(), nullptr);
    PaintBoundingBoxForSplitTabs(*recorder.canvas());
  }

  // Paint slot views in z-order using the cache maintained by
  // TabContainer, exactly like TabContainer::PaintChildren() does.
  // The cache is only rebuilt after tabs are added, removed, reordered,
  // activated, grouped or split, so the steady state costs nothing per paint.
  // Collecting and sorting every slot view here on each paint was O(n log n)
  // per frame, which is noticeable with many tabs since a scrollable strip
  // repaints on every wheel tick and every animation frame.
  UpdateZOrderCacheIfDirty();
  for (const ZOrderableTabContainerElement& child : z_ordered_children_cache_) {
    // Views that own a layer are composited separately.
    if (!child.view()->layer()) {
      child.view()->Paint(paint_info);
    }
  }

  if (!ShouldShowVerticalTabs()) {
    return;
  }

  // Paint the separator after all tabs so it appears on top
  if (separator_ && separator_->GetVisible()) {
    separator_->Paint(paint_info);
  }

  // Paint scroll bar
  if (!scroll_bar_->layer() && scroll_bar_->GetVisible()) {
    scroll_bar_->Paint(paint_info);
  }
}

void BraveTabContainer::SetTabSlotVisibility() {
  // During multiple tab closing including group, this method could be called
  // but group_views_ could be empty already. We should clear group info in tabs
  // in that case.
  // https://github.com/brave/brave-browser/issues/39298
  for (Tab* tab : layout_helper_->GetTabs()) {
    if (std::optional<tab_groups::TabGroupId> group = tab->group();
        group && !group_views_.contains(*group)) {
      tab->SetGroup(std::nullopt);
    }
  }

  // The superclass call below queries ShouldTabBeVisible() for every tab;
  // precompute what those queries need so one pass is O(n log n) instead of
  // O(n^2).
  if (GetScrollDirection()) {
    VisibilityPassCache cache;
    cache.pinned_tab_count = layout_helper_->GetPinnedTabCount();
    cache.pinned_tabs_area_bottom = GetPinnedTabsAreaBottom();
    cache.pinned_tabs_area_boundary = GetPinnedTabsAreaBoundary();
    std::vector<std::pair<const Tab*, size_t>> indices;
    indices.reserve(tabs_view_model_.view_size());
    for (size_t i = 0; i < tabs_view_model_.view_size(); ++i) {
      indices.emplace_back(tabs_view_model_.view_at(i), i);
    }
    cache.tab_indices = base::flat_map<const Tab*, size_t>(std::move(indices));
    visibility_pass_cache_.emplace(std::move(cache));
  }

  TabContainer::SetTabSlotVisibility();

  visibility_pass_cache_.reset();

  if (GetScrollDirection()) {
    // Even though TabContainer::SetTabSlotVisibility() already updates the
    // bounds of the group views for certain cases, we need to update them again
    // https://github.com/brave/brave-browser/issues/51786#issuecomment-3716778522
    for (auto& [_, group_views] : group_views_) {
      group_views->UpdateBounds();
    }
  }
}

void BraveTabContainer::InvalidateIdealBounds() {
  if (GetScrollDirection()) {
    last_layout_size_ = std::nullopt;
  }

  if (IsAnimating()) {
    // In case of there's an animation in progress, we need to stop it first
    // before invalidating the ideal bounds. Otherwise, newly calculated ideal
    // bounds will be ignored.
    CancelAnimation();
  }

  TabContainer::InvalidateIdealBounds();
  UpdatePinnedUnpinnedSeparator();
}

void BraveTabContainer::Layout(PassKey) {
  const auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    LayoutSuperclass<TabContainer>(this);
    return;
  }

  // We don't need to layout if the height is 0 as it's invisible.
  if (scroll_direction == views::LayoutOrientation::kVertical && !height()) {
    UpdateAccessibleTabIndicesIfNeeded();
    return;
  }

  // If size hasn't changed since last layout, no need to relayout tabs. This
  // doesn't hold for the horizontal strip: tabs are sized for the width
  // available to the tab strip, which can change while its size doesn't (e.g.
  // scroll buttons are shown or hidden). TabStrip::Layout() relies on this
  // layout to pick up such changes.
  if (scroll_direction == views::LayoutOrientation::kVertical &&
      last_layout_size_ == size()) {
    UpdateAccessibleTabIndicesIfNeeded();
    return;
  }

  LayoutSuperclass<TabContainer>(this);

  // After superclass layout, update clip path based on scroll_offset
  SetTabSlotVisibility();
  UpdateClipPathForSlotViews();
  UpdatePinnedUnpinnedSeparator();

  UpdateScrollBarBounds();

  last_layout_size_ = size();
}

void BraveTabContainer::ScrollTabToBeVisible(Tab* tab) {
  if (tab->data().pinned) {
    return;
  }

  auto scroll_direction = GetScrollDirection();
  if (!scroll_direction.has_value()) {
    return;
  }

  auto tab_index = tabs_view_model_.GetIndexOfView(tab);
  CHECK(tab_index);

  const gfx::Rect tab_ideal_bounds = tabs_view_model_.ideal_bounds(*tab_index);
  const int pinned_tabs_area_boundary = GetPinnedTabsAreaBoundary();

  if (scroll_direction == views::LayoutOrientation::kVertical) {
    const int tab_top = tab_ideal_bounds.y();
    const int visible_area_top = pinned_tabs_area_boundary;

    if (tab_top < visible_area_top) {
      // Make new tab top to be the tabs::kMarginForVerticalTabContainers below
      // pinned tabs area.
      auto new_offset = scroll_offset_ - (visible_area_top - tab_top) -
                        tabs::kMarginForVerticalTabContainers;
      new_offset = std::clamp(new_offset, 0, GetMaxScrollOffset());
      SetScrollOffset(new_offset);
      return;
    }

    const int tab_bottom = tab_ideal_bounds.bottom();
    const int visible_area_bottom = height();
    if (tab_bottom > visible_area_bottom) {
      // Make bottom of the tab be at the bottom of visible area bottom padded
      // by tabs::kMarginForVerticalTabContainers.
      auto new_offset = scroll_offset_ + (tab_bottom - visible_area_bottom) +
                        tabs::kMarginForVerticalTabContainers;
      new_offset = std::clamp(new_offset, 0, GetMaxScrollOffset());
      SetScrollOffset(new_offset);
      return;
    }
  } else {
    const int tab_left = tab_ideal_bounds.x();
    const int visible_area_left = pinned_tabs_area_boundary;

    if (tab_left < visible_area_left) {
      // Make tab left to be the the right of pinned tabs area.
      auto new_offset = scroll_offset_ - (visible_area_left - tab_left);
      new_offset = std::clamp(new_offset, 0, GetMaxScrollOffset());
      SetScrollOffset(new_offset);
      return;
    }

    const int tab_right = tab_ideal_bounds.right();
    const int visible_area_right = width();
    if (tab_right > visible_area_right) {
      // Make right of the tab be at the right of visible area
      auto new_offset = scroll_offset_ + (tab_right - visible_area_right);
      new_offset = std::clamp(new_offset, 0, GetMaxScrollOffset());
      SetScrollOffset(new_offset);
      return;
    }
  }
}

void BraveTabContainer::OnScrollableHorizontalTabStripPrefChanged() {
  // only called when tabs::kBraveScrollableTabStrip feature flag is enabled.

  // Refreshs all small accent icon layers of tabs.
  int tab_count = GetTabCount();
  for (int i = 0; i < tab_count; ++i) {
    BraveTab* tab = views::AsViewClass<BraveTab>(GetTabAtModelIndex(i));
    CHECK(tab);
    tab->UpdateSmallAccentIconLayer();
  }

  if (!IsHorizontalScrollableTabStripEnabled()) {
    SetScrollOffset(0);

    // No matter scroll offset has changed or not, we should force re-layout
    // and re-evaluating visibility of all. i.e. ScrollOffset hasn't changed,
    // we should still force all slot views to be visible and ideal bounds of
    // them to be recalculated.
    last_layout_size_ = std::nullopt;
    InvalidateIdealBounds();
    UpdateIdealBounds();
    SetTabSlotVisibility();
    UpdateClipPathForSlotViews();
    return;
  }

  InvalidateIdealBounds();
  InvalidateLayout();
}

void BraveTabContainer::UpdateScrollBarVisibility() {
  if (!scroll_bar_) {
    return;
  }

  const auto scroll_bar_mode = GetScrollBarMode();
  const bool should_show_scroll_bar =
      scroll_bar_mode == views::ScrollView::ScrollBarMode::kEnabled &&
      GetUnpinnedTabsViewportHeight() < GetUnpinnedTabsTotalHeight();
  if (should_show_scroll_bar == scroll_bar_->GetVisible()) {
    return;
  }

  scroll_bar_->SetVisible(should_show_scroll_bar);

  // "Ignored" removes the scrollbar from the accessibility tree.
  // "IsLeaf" removes their children (e.g. the buttons and thumb).
  const bool is_scroll_bar_disabled =
      scroll_bar_mode == views::ScrollView::ScrollBarMode::kDisabled;
  scroll_bar_->GetViewAccessibility().SetIsIgnored(is_scroll_bar_disabled);
  scroll_bar_->GetViewAccessibility().SetIsLeaf(is_scroll_bar_disabled);

  UpdateScrollBarBounds();
  UpdatePinnedUnpinnedSeparator();

  if (vertical_tab_strip_region_view_) {
    vertical_tab_strip_region_view_->OnScrollBarVisibilityChanged();
  }
}

void BraveTabContainer::UpdateScrollBarBounds() {
  if (!scroll_bar_ || !scroll_bar_->GetVisible()) {
    return;
  }

  CHECK_EQ(*GetScrollDirection(), views::LayoutOrientation::kVertical);

  const int pinned_tabs_area_boundary = GetPinnedTabsAreaBoundary();

  // Vertical scrollbar on the right side
  scroll_bar_->SetBounds(width() - scroll_bar_->GetThickness(),
                         pinned_tabs_area_boundary, scroll_bar_->GetThickness(),
                         height() - pinned_tabs_area_boundary);

  UpdateScrollBarState();

  if (scroll_bar_->GetVisible()) {
    scroll_bar_->SchedulePaint();
  }
}

void BraveTabContainer::UpdateScrollBarState() {
  if (!scroll_bar_) {
    return;
  }

  if (scroll_bar_->GetVisible()) {
    scroll_bar_->Update(GetUnpinnedTabsViewportHeight(),
                        GetUnpinnedTabsTotalHeight(), scroll_offset_);
    GetViewAccessibility().SetScrollYMin(scroll_bar_->GetMinPosition());
    GetViewAccessibility().SetScrollYMax(scroll_bar_->GetMaxPosition());
  } else {
    scroll_bar_->Update(0, 0, 0);
    GetViewAccessibility().SetScrollYMin(0);
    GetViewAccessibility().SetScrollYMax(0);
  }
}

bool BraveTabContainer::HandleScroll(int offset) {
  if (offset == 0) {
    return false;
  }

  const auto scroll_direction = GetScrollDirection();
  if (!scroll_direction.has_value()) {
    return false;
  }

  // Apply the scroll offset
  int new_offset = scroll_offset_ - offset;
  new_offset = std::clamp(new_offset, 0, GetMaxScrollOffset());
  SetScrollOffset(new_offset);
  return true;
}

std::optional<views::LayoutOrientation> BraveTabContainer::GetScrollDirection()
    const {
  if (ShouldShowVerticalTabs()) {
    return views::LayoutOrientation::kVertical;
  }

  if (IsHorizontalScrollableTabStripEnabled()) {
    return views::LayoutOrientation::kHorizontal;
  }

  return std::nullopt;
}

void BraveTabContainer::OnSplitCreated(const std::vector<int>& indices) {
  UpdateTabsBorderInSplitTab(indices);
  // TabContainer::OnSplitCreated() is intentionally not called, so mirror
  // its cache invalidation: tabs joining a split become selected, which
  // changes their z-value (see Tab::GetZValue()).
  MarkZOrderCacheDirty();
}

void BraveTabContainer::OnSplitRemoved(const std::vector<int>& indices) {
  UpdateTabsBorderInSplitTab(indices);
  // See OnSplitCreated().
  MarkZOrderCacheDirty();
}

void BraveTabContainer::OnSplitContentsChanged(
    const std::vector<int>& indices) {
  UpdateTabsBorderInSplitTab(indices);
}

bool BraveTabContainer::OnMouseWheel(const ui::MouseWheelEvent& event) {
  const auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return TabContainer::OnMouseWheel(event);
  }

  if (HandleScroll(CalculateScrollOffset(event, *scroll_direction))) {
    return true;
  }

  return TabContainer::OnMouseWheel(event);
}

void BraveTabContainer::OnScrollEvent(ui::ScrollEvent* event) {
  const auto scroll_direction = GetScrollDirection();
  if (!scroll_direction.has_value()) {
    TabContainer::OnScrollEvent(event);
    return;
  }

  if (HandleScroll(CalculateScrollOffset(*event, *scroll_direction))) {
    event->SetHandled();
    return;
  }

  TabContainer::OnScrollEvent(event);
}

views::View* BraveTabContainer::TargetForRect(views::View* root,
                                              const gfx::Rect& rect) {
  const auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return TabContainer::TargetForRect(root, rect);
  }

  if (scroll_bar_ && scroll_bar_->GetVisible() &&
      scroll_bar_->bounds().Intersects(rect)) {
    gfx::Rect rect_in_scroll_bar_coords =
        views::View::ConvertRectToTarget(this, scroll_bar_, rect);
    return scroll_bar_->GetEventHandlerForRect(rect_in_scroll_bar_coords);
  }

  auto* target = TabContainer::TargetForRect(root, rect);
  if (!target || target->clip_path().isEmpty()) {
    return target;
  }

  // In case the target has clip path, check if the center point of the rect is
  // in the clip path.
  gfx::Point point_in_target_coords =
      views::View::ConvertPointToTarget(this, target, rect.CenterPoint());
  if (target->clip_path().contains(
          gfx::PointToSkPoint(point_in_target_coords))) {
    return target;
  }

  // If the target is not a Tab and target's clipped we should see if we should
  // fallback to another tab
  if (!views::IsViewClass<Tab>(target)) {
    if (auto* tab = FindTabHitByPoint(rect.CenterPoint())) {
      return tab;
    }
  }

  return this;
}

bool BraveTabContainer::IsPointInTab(
    Tab* tab,
    const gfx::Point& point_in_tabstrip_coords) {
  auto in_point = TabContainer::IsPointInTab(tab, point_in_tabstrip_coords);
  if (!in_point || tab->clip_path().isEmpty()) {
    return in_point;
  }

  // In case the |tab| has clip path, check if the point is in the clip path.
  gfx::Point point_in_tab_coords =
      views::View::ConvertPointToTarget(this, tab, point_in_tabstrip_coords);
  return tab->clip_path().contains(gfx::PointToSkPoint(point_in_tab_coords));
}

void BraveTabContainer::AnimateToIdealBounds() {
  // TabContainer::AddTabs() runs or posts this pass after its inserts. While
  // locked, OnUnlockLayout() lays out the whole strip instead.
  if (layout_locked_) {
    return;
  }

  if (GetScrollDirection() == views::LayoutOrientation::kVertical) {
    // Pre-compute ideal bounds so we can snap expanding tabs before the base
    // method sets up animations. When a collapsed group is expanded, its tabs
    // go from height 0 to full height. Without this, BoundsAnimator animates
    // that transition, making favicons appear to grow. By snapping first,
    // AnimateTabSlotViewTo() sees they're already at target and skips them,
    // while tabs below still animate smoothly into position.
    UpdateIdealBounds();

    for (int i = 0; i < GetTabCount(); ++i) {
      Tab* tab = GetTabAtModelIndex(i);
      if (tab->bounds().height() == 0 && tab->group().has_value() &&
          !controller_->IsGroupCollapsed(*tab->group())) {
        tab->SetBoundsRect(tabs_view_model_.ideal_bounds(i));
      }
    }
  }

  TabContainer::AnimateToIdealBounds();

  if (!GetScrollDirection()) {
    return;
  }

  // We need to update the visibility of the tab slot views after the animation
  // is kicked off. TabContainer::AnimateToIdealBounds() calls
  // UpdateIdealBounds() but it doesn't call SetTabSlotVisibility().
  // https://github.com/brave/brave-browser/issues/51781
  SetTabSlotVisibility();
}

void BraveTabContainer::UpdateIdealBounds() {
  TabContainer::UpdateIdealBounds();

  auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return;
  }

  // Adjust ideal bounds of unpinned tabs by scroll_offset_
  int tab_count = GetTabCount();
  for (int i = 0; i < tab_count; ++i) {
    Tab* tab = GetTabAtModelIndex(i);
    CHECK(tab);
    if (tab->data().pinned) {
      continue;
    }

    gfx::Rect bounds = tabs_view_model_.ideal_bounds(i);
    if (scroll_direction == views::LayoutOrientation::kVertical) {
      bounds.set_y(bounds.y() - scroll_offset_);
    } else {
      bounds.set_x(bounds.x() - scroll_offset_);
    }
    tabs_view_model_.set_ideal_bounds(i, bounds);
  }

  // Also move group views by scroll_offset
  for (auto& [group_id, _] : group_views_) {
    auto& bounds = layout_helper_->group_header_ideal_bounds().at(group_id);
    if (scroll_direction == views::LayoutOrientation::kVertical) {
      bounds.set_y(bounds.y() - scroll_offset_);
    } else {
      bounds.set_x(bounds.x() - scroll_offset_);
    }
  }

  ClampScrollOffset();
  UpdateScrollBarVisibility();
  UpdateScrollBarBounds();
}

void BraveTabContainer::OnTabSlotAnimationProgressed(TabSlotView* view) {
  TabContainer::OnTabSlotAnimationProgressed(view);

  if (!GetScrollDirection()) {
    return;
  }

  if (Tab* tab = views::AsViewClass<Tab>(view)) {
    if (tab->data().pinned) {
      return;
    }
  }

  UpdateClipPathForChildren(view, GetPinnedTabsAreaBoundary());

  if (!bounds_animator_.IsAnimating()) {
    // Do not try clamp scroll offset when there's ongoing animation.
    // This could cause infinite loop.
    // More specifically, when ShouldRenderRichAnimation() returns false,
    // then we could be in the middle of canceling animation, and checking if
    // animation queue is empty in a while loop - see BoundsAnimator::Cancel. As
    // ClampScrollOffset() could queue another animation for slot views, we
    // should not try clamp scroll offset.
    // https://github.com/brave/brave-browser/issues/52044
    ClampScrollOffset();
  }
}

void BraveTabContainer::SetActiveTab(std::optional<size_t> prev_active_index,
                                     std::optional<size_t> new_active_index) {
  TabContainer::SetActiveTab(prev_active_index, new_active_index);
  // Scroll to make the active tab visible for both vertical and horizontal
  // scrollable tab strip. ScrollTabToBeVisible no-ops when not scrollable.
  // While the layout is locked (session restore) ideal bounds aren't computed
  // yet. OnUnlockLayout() scrolls to the active tab once they are.
  if (GetScrollDirection() && !layout_locked_ && new_active_index.has_value()) {
    ScrollTabToBeVisible(GetTabAtModelIndex(*new_active_index));
  }
}

std::optional<BrowserRootView::DropIndex> BraveTabContainer::GetDropIndex(
    const ui::DropTargetEvent& event) {
  if (!ShouldShowVerticalTabs()) {
    return TabContainer::GetDropIndex(event);
  }

  // Force animations to stop, otherwise it makes the index calculation
  // tricky.
  CompleteAnimationAndLayout();

  const int x = GetMirroredXInView(event.x());
  const int y = event.y();

  std::vector<TabSlotView*> views = layout_helper_->GetTabSlotViews();

  // Loop until we find a tab or group header that intersects |event|'s
  // location.
  for (TabSlotView* view : views) {
    const int max_y = view->y() + view->height();
    const int max_x = view->x() + view->width();
    if (y >= max_y) {
      continue;
    }

    if (view->GetTabSlotViewType() == TabSlotView::ViewType::kTab) {
      Tab* const tab = static_cast<Tab*>(view);

      // Closing tabs should be skipped.
      if (tab->closing()) {
        continue;
      }

      const bool is_tab_pinned = tab->data().pinned;

      // When dropping text or links onto pinned tabs, we need to take the
      // x-axis position into consideration.
      if (is_tab_pinned && x >= max_x) {
        continue;
      }

      const int model_index = GetModelIndexOf(tab).value();
      const bool first_in_group =
          tab->group().has_value() &&
          model_index == controller_->GetFirstTabInGroup(tab->group().value());

      const int hot_height = tab->height() / 4;
      const int hot_width = tab->width() / 4;

      if (is_tab_pinned ? x >= (max_x - hot_width)
                        : y >= (max_y - hot_height)) {
        return BrowserRootView::DropIndex{
            .index = model_index + 1,
            .relative_to_index = kInsertBeforeIndex,
            .group_inclusion = kDontIncludeInGroup};
      }

      if (is_tab_pinned ? x < tab->x() + hot_width
                        : y < tab->y() + hot_height) {
        return BrowserRootView::DropIndex{
            .index = model_index,
            .relative_to_index = kInsertBeforeIndex,
            .group_inclusion =
                first_in_group ? kIncludeInGroup : kDontIncludeInGroup};
      }

      return BrowserRootView::DropIndex{.index = model_index,
                                        .relative_to_index = kReplaceIndex,
                                        .group_inclusion = kIncludeInGroup};
    } else {
      TabGroupHeader* const group_header = static_cast<TabGroupHeader*>(view);
      const int first_tab_index =
          controller_->GetFirstTabInGroup(group_header->group().value())
              .value();
      return BrowserRootView::DropIndex{
          .index = first_tab_index,
          .relative_to_index = kInsertBeforeIndex,
          .group_inclusion = y >= max_y - group_header->height() / 2
                                 ? kIncludeInGroup
                                 : kDontIncludeInGroup};
    }
  }

  // The drop isn't over a tab, add it to the end.
  return BrowserRootView::DropIndex{.index = GetTabCount(),
                                    .relative_to_index = kInsertBeforeIndex,
                                    .group_inclusion = kDontIncludeInGroup};
}

// BraveTabContainer::DropArrow:
// ----------------------------------------------------------
BraveTabContainer::DropArrow::DropArrow(const BrowserRootView::DropIndex& index,
                                        Position position,
                                        bool beneath,
                                        views::Widget* context)
    : index_(index), position_(position), beneath_(beneath) {
  arrow_window_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.z_order = ui::ZOrderLevel::kFloatingUIElement;
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.accept_events = false;

  // All drop images has the same size.
  const gfx::ImageSkia* drop_image =
      GetDropArrowImage(Position::Horizontal, false);
  params.bounds = gfx::Rect(drop_image->width(), drop_image->height());

  params.context = context->GetNativeWindow();
  arrow_window_->Init(std::move(params));
  arrow_view_ =
      arrow_window_->SetContentsView(std::make_unique<views::ImageView>());
  arrow_view_->SetImage(
      ui::ImageModel::FromImageSkia(*GetDropArrowImage(position_, beneath_)));

  arrow_window_->Show();
}

BraveTabContainer::DropArrow::~DropArrow() = default;

void BraveTabContainer::DropArrow::SetBeneath(bool beneath) {
  if (beneath_ == beneath) {
    return;
  }

  beneath_ = beneath;
  arrow_view_->SetImage(
      ui::ImageModel::FromImageSkia(*GetDropArrowImage(position_, beneath)));
}

void BraveTabContainer::DropArrow::SetWindowBounds(const gfx::Rect& bounds) {
  arrow_window_->SetBounds(bounds);
}

void BraveTabContainer::HandleDragUpdate(
    const std::optional<BrowserRootView::DropIndex>& index) {
  if (!ShouldShowVerticalTabs()) {
    TabContainer::HandleDragUpdate(index);
    return;
  }
  SetDropArrow(index);
}

void BraveTabContainer::HandleDragExited() {
  if (!ShouldShowVerticalTabs()) {
    TabContainer::HandleDragExited();
    return;
  }
  SetDropArrow({});
}

void BraveTabContainer::ScrollToPosition(views::ScrollBar* source,
                                         int position) {
  SetScrollOffset(std::clamp(position, 0, GetMaxScrollOffset()));
}

int BraveTabContainer::GetScrollIncrement(views::ScrollBar* source,
                                          bool is_page,
                                          bool is_positive) {
  return tabs::kVerticalTabHeight;
}

gfx::Rect BraveTabContainer::GetDropBounds(int drop_index,
                                           bool drop_before,
                                           bool drop_in_group,
                                           bool* is_beneath) {
  DCHECK_NE(drop_index, -1);

  // The center is determined along the x-axis if it's pinned, or along the
  // y-axis if not.
  int center = -1;

  if (GetTabCount() == 0) {
    // If the tabstrip is empty, it doesn't matter where the drop arrow goes.
    // The tabstrip can only be transiently empty, e.g. during shutdown.
    return gfx::Rect();
  }

  Tab* tab = GetTabAtModelIndex(std::min(drop_index, GetTabCount() - 1));

  const bool is_tab_pinned = tab->data().pinned;

  const bool first_in_group =
      drop_index < GetTabCount() && tab->group().has_value() &&
      GetModelIndexOf(tab) ==
          controller_->GetFirstTabInGroup(tab->group().value());

  if (!drop_before || !first_in_group || drop_in_group) {
    // Dropping between tabs, or between a group header and the group's first
    // tab.
    center = is_tab_pinned ? tab->x() : tab->y();
    const int length = is_tab_pinned ? tab->width() : tab->height();
    if (drop_index < GetTabCount()) {
      center += drop_before ? -(tabs::kVerticalTabsSpacing / 2) : (length / 2);
    } else {
      center += length + (tabs::kVerticalTabsSpacing / 2);
    }
  } else {
    // Dropping before a group header.
    TabGroupHeader* const header = group_views_[tab->group().value()]->header();
    // Since there is no tab group in pinned tabs, there is no need to
    // consider the x-axis.
    center = header->y() + tabs::kVerticalTabsSpacing / 2;
  }

  // Since all drop indicator images are the same size, we will use the right
  // arrow image to determine the height and width.
  const gfx::ImageSkia* drop_image = GetDropArrowImage(
      BraveTabContainer::DropArrow::Position::Horizontal, false);

  // Determine the screen bounds.
  gfx::Point drop_loc(is_tab_pinned ? center - drop_image->width() / 2 : 0,
                      is_tab_pinned ? tab->y() - drop_image->height()
                                    : center - drop_image->height() / 2);
  ConvertPointToScreen(this, &drop_loc);
  gfx::Rect drop_bounds(drop_loc.x(), drop_loc.y(), drop_image->width(),
                        drop_image->height());

  // If the rect doesn't fit on the monitor, push the arrow to the bottom.
  display::Screen* screen = display::Screen::Get();
  display::Display display = screen->GetDisplayMatching(drop_bounds);
  *is_beneath = !display.bounds().Contains(drop_bounds);

  if (*is_beneath) {
    drop_bounds.Offset(
        is_tab_pinned ? 0 : drop_bounds.width() + tab->width(),
        is_tab_pinned ? drop_bounds.height() + tab->height() : 0);
  }

  return drop_bounds;
}

gfx::ImageSkia* BraveTabContainer::GetDropArrowImage(
    BraveTabContainer::DropArrow::Position pos,
    bool beneath) {
  using Position = BraveTabContainer::DropArrow::Position;
  using RotationAmount = SkBitmapOperations::RotationAmount;
  static base::NoDestructor<
      base::flat_map<std::pair<Position, bool>, gfx::ImageSkia>>
      drop_images([] {
        gfx::ImageSkia* top_arrow_image =
            ui::ResourceBundle::GetSharedInstance().GetImageSkiaNamed(
                IDR_TAB_DROP_UP);

        base::flat_map<std::pair<Position, bool>, gfx::ImageSkia>
            position_to_images;

        position_to_images.emplace(std::make_pair(Position::Vertical, true),
                                   *top_arrow_image);
        position_to_images.emplace(
            std::make_pair(Position::Horizontal, false),
            gfx::ImageSkiaOperations::CreateRotatedImage(
                *top_arrow_image, RotationAmount::ROTATION_90_CW));
        position_to_images.emplace(
            std::make_pair(Position::Vertical, false),
            gfx::ImageSkiaOperations::CreateRotatedImage(
                *top_arrow_image, RotationAmount::ROTATION_180_CW));
        position_to_images.emplace(
            std::make_pair(Position::Horizontal, true),
            gfx::ImageSkiaOperations::CreateRotatedImage(
                *top_arrow_image, RotationAmount::ROTATION_270_CW));
        return position_to_images;
      }());
  return &drop_images->find(std::make_pair(pos, beneath))->second;
}

void BraveTabContainer::SetDropArrow(
    const std::optional<BrowserRootView::DropIndex>& index) {
  if (!index) {
    controller_->OnDropIndexUpdate(std::nullopt, false);
    drop_arrow_.reset();
    return;
  }

  // Let the controller know of the index update.
  controller_->OnDropIndexUpdate(
      index->index,
      index->relative_to_index ==
          BrowserRootView::DropIndex::RelativeToIndex::kInsertBeforeIndex);

  if (drop_arrow_ && (index == drop_arrow_->index())) {
    return;
  }

  bool is_beneath = false;
  gfx::Rect drop_bounds = GetDropBounds(
      index->index,
      index->relative_to_index ==
          BrowserRootView::DropIndex::RelativeToIndex::kInsertBeforeIndex,
      index->group_inclusion ==
          BrowserRootView::DropIndex::GroupInclusion::kIncludeInGroup,
      &is_beneath);

  if (!drop_arrow_) {
    DropArrow::Position position = DropArrow::Position::Vertical;
    if (GetTabCount() > 0) {
      Tab* tab = GetTabAtModelIndex(0);
      position = tab->data().pinned ? DropArrow::Position::Vertical
                                    : DropArrow::Position::Horizontal;
    }
    drop_arrow_ =
        std::make_unique<DropArrow>(*index, position, is_beneath, GetWidget());
  } else {
    drop_arrow_->set_index(*index);
    drop_arrow_->SetBeneath(is_beneath);
  }

  // Reposition the window.
  drop_arrow_->SetWindowBounds(drop_bounds);
}

void BraveTabContainer::UpdateTabsBorderInSplitTab(
    const std::vector<int>& indices) {
  for (auto& index : indices) {
    if (!controller_->IsValidModelIndex(index)) {
      // In case the tiled tab is not in this container, this can happen.
      // For instance, this container is for pinned tabs but tabs in the tile
      // are unpinned.
      return;
    }

    // Tab's border varies per split view state.
    // See BraveVerticalTabStyle::GetContentsInsets().
    GetTabAtModelIndex(index)->UpdateInsets();
  }

  AnimateToIdealBounds();
}

int BraveTabContainer::GetPinnedTabsAreaBottom() const {
  const int pinned_tab_count = layout_helper_->GetPinnedTabCount();
  if (pinned_tab_count == 0) {
    return 0;
  }

  // Note that we should use ideal bounds instead of current bounds of the
  // last pinned tab because the pinned tab could be being dragged over
  // unpinned tab area.
  int bottom = GetIdealBounds(pinned_tab_count - 1).bottom() +
               tabs::kMarginForVerticalTabContainers;  // spacing after the last
                                                       // pinned tab

  // Add separator height if we have both pinned and unpinned tabs
  if (pinned_tab_count < GetTabCount()) {
    // Note that we don't add spacing after the separator as unpinned tabs will
    // be laid out with spacing regardless of the separator.
    bottom += tabs::kPinnedUnpinnedSeparatorHeight;
  }

  return bottom;
}

int BraveTabContainer::GetPinnedTabsAreaBoundary() const {
  auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return GetPinnedTabsAreaBottom();
  }
  if (scroll_direction == views::LayoutOrientation::kVertical) {
    return GetPinnedTabsAreaBottom();
  }

  // For horizontal tabs, calculate the right boundary
  const int pinned_tab_count = layout_helper_->GetPinnedTabCount();
  if (pinned_tab_count == 0) {
    return 0;
  }

  // Note that we should use ideal bounds instead of current bounds of the
  // last pinned tab because the pinned tab could be being dragged over
  // unpinned tab area.
  return GetIdealBounds(pinned_tab_count - 1).right();
}

void BraveTabContainer::SetScrollOffset(int offset) {
  const auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return;
  }

  if (offset == scroll_offset_) {
    return;
  }

  // Callers must pass offset in [0, GetMaxScrollOffset()].
  const int delta = offset - scroll_offset_;
  scroll_offset_ = offset;

  if (!ScrollByDelta(delta)) {
    // The fast path declined: the strip is not settled (a layout is
    // pending, an animation or drag session is running, or the layout is
    // locked), so the new offset needs the full layout. Reset the layout
    // size so it runs even though the size did not change.
    last_layout_size_ = std::nullopt;
    CompleteAnimationAndLayout();
  }
  UpdateScrollBarState();

  if (scroll_direction == views::LayoutOrientation::kHorizontal) {
    horizontal_scroll_offset_changed_callbacks_.Notify();
  }
}

bool BraveTabContainer::ScrollByDelta(int delta) {
  // The fast path only applies to a settled vertical strip: ideal bounds and
  // view bounds agree and were computed for the current size. Anything else
  // (pending layout, running animation, drag session, locked layout) goes
  // through the full layout, which also handles those cases today.
  if (GetScrollDirection() != views::LayoutOrientation::kVertical ||
      layout_locked_ || last_layout_size_ != size() || IsAnimating() ||
      IsDragSessionActive()) {
    return false;
  }

  // A scroll does not change the layout, only where it is placed relative
  // to the viewport. Shift the ideal bounds that UpdateIdealBounds() already
  // produced instead of recomputing them: the result is identical to what
  // UpdateIdealBounds() would compute for the new offset.
  const int tab_count = GetTabCount();
  for (int i = 0; i < tab_count; ++i) {
    if (GetTabAtModelIndex(i)->data().pinned) {
      continue;
    }
    gfx::Rect bounds = tabs_view_model_.ideal_bounds(i);
    bounds.Offset(0, -delta);
    tabs_view_model_.set_ideal_bounds(i, bounds);
  }
  for (auto& [group_id, _] : group_views_) {
    layout_helper_->group_header_ideal_bounds().at(group_id).Offset(0, -delta);
  }

  // The visibility pass reads the ideal bounds shifted above, so it sees the
  // new offset without recomputing anything.
  SnapToIdealBounds();
  SetTabSlotVisibility();
  UpdateClipPathForSlotViews();
  SchedulePaint();
  return true;
}

base::CallbackListSubscription
BraveTabContainer::RegisterHorizontalScrollOffsetChangedCallback(
    base::RepeatingClosure callback) {
  return horizontal_scroll_offset_changed_callbacks_.Add(std::move(callback));
}

void BraveTabContainer::RefreshGroupHeaderVisuals() {
  for (auto& [_, group_views] : group_views_) {
    group_views->OnGroupVisualsChanged();
  }
}

std::pair<TabSlotView*, TabSlotView*>
BraveTabContainer::FindVisibleUnpinnedSlotViews() const {
  auto is_slot_visible = [this](TabSlotView* view) {
    if (view->GetTabSlotViewType() == TabSlotView::ViewType::kTab) {
      Tab* tab = static_cast<Tab*>(view);
      // Skip pinned tabs
      if (tab->data().pinned) {
        return false;
      }

      // Skip closing tabs. Closing tabs are visible but should not be
      // considered when calculating the max scroll offset.
      if (tab->closing()) {
        return false;
      }

      // Tabs in collapsed group are not visible
      if (auto group = tab->group()) {
        return !controller_->IsGroupCollapsed(*group);
      }

      return true;
    }

    // Group header is always visible
    return true;
  };

  std::vector<TabSlotView*> slot_views = layout_helper_->GetTabSlotViews();
  TabSlotView* first_visible = nullptr;
  TabSlotView* last_visible = nullptr;

  // Find first visible unpinned slot view
  // is_slot_visible already checks if the slot is unpinned
  for (TabSlotView* view : slot_views) {
    if (is_slot_visible(view)) {
      first_visible = view;
      break;
    }
  }

  // Find last visible unpinned slot view
  // is_slot_visible already checks if the slot is unpinned
  for (auto it = slot_views.rbegin(); it != slot_views.rend(); ++it) {
    TabSlotView* view = *it;
    if (is_slot_visible(view)) {
      last_visible = view;
      break;
    }
  }

  return std::make_pair(first_visible, last_visible);
}

gfx::Rect BraveTabContainer::GetIdealBoundsOf(TabSlotView* slot_view) const {
  if (slot_view->GetTabSlotViewType() == TabSlotView::ViewType::kTab) {
    Tab* tab = static_cast<Tab*>(slot_view);
    std::optional<int> model_index = GetModelIndexOf(tab);
    if (model_index.has_value()) {
      return tabs_view_model_.ideal_bounds(model_index.value());
    }
  } else {
    // Group header
    TabGroupHeader* group_header = static_cast<TabGroupHeader*>(slot_view);
    if (group_header->group().has_value()) {
      // The bounds may not be computed yet, e.g. while the layout is locked.
      if (const auto* bounds =
              base::FindOrNull(layout_helper_->group_header_ideal_bounds(),
                               group_header->group().value())) {
        return *bounds;
      }
    }
  }
  return gfx::Rect();
}

int BraveTabContainer::GetUnpinnedTabsTotalHeight() const {
  const int pinned_tab_count = layout_helper_->GetPinnedTabCount();
  const int tab_count = GetTabCount();
  if (tab_count == pinned_tab_count) {
    // No pinned tabs, so the total height is 0
    return 0;
  }

  auto [first_slot_view, last_slot_view] = FindVisibleUnpinnedSlotViews();
  if (!first_slot_view || !last_slot_view) {
    // All tabs may already have data().pinned == true (set eagerly via
    // TabModel::UpdateProperties during MoveTabsRecursive) while the layout
    // helper still has a stale count. This can happen mid-notification when
    // pinning a split - both tabs get UpdateProperties at once, but
    // layout_helper_ is updated one notification at a time.
    return 0;
  }
  int total_height = 0;

  const gfx::Rect first_bounds = GetIdealBoundsOf(first_slot_view);
  const gfx::Rect last_bounds = GetIdealBoundsOf(last_slot_view);

  total_height += std::max(0, last_bounds.bottom() - first_bounds.y());

  // Add margins
  total_height += 2 * tabs::kMarginForVerticalTabContainers;

  return total_height;
}

int BraveTabContainer::GetUnpinnedTabsViewportHeight() const {
  return height() - GetPinnedTabsAreaBottom();
}

int BraveTabContainer::GetUnpinnedTabsTotalSize() const {
  auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return 0;
  }

  if (scroll_direction == views::LayoutOrientation::kVertical) {
    return GetUnpinnedTabsTotalHeight();
  }

  // For horizontal tabs, calculate total width from visible unpinned slots
  auto [first_slot_view, last_slot_view] = FindVisibleUnpinnedSlotViews();
  if (!first_slot_view || !last_slot_view) {
    return 0;
  }

  const gfx::Rect first_bounds = GetIdealBoundsOf(first_slot_view);
  const gfx::Rect last_bounds = GetIdealBoundsOf(last_slot_view);
  return std::max(0, last_bounds.right() - first_bounds.x());
}

int BraveTabContainer::GetUnpinnedTabsViewportSize() const {
  auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return 0;
  }

  if (scroll_direction == views::LayoutOrientation::kVertical) {
    return GetUnpinnedTabsViewportHeight();
  }

  // For horizontal tabs, calculate viewport width
  return width() - GetPinnedTabsAreaBoundary();
}

int BraveTabContainer::GetMaxScrollOffset() const {
  auto scroll_direction = GetScrollDirection();
  if (!scroll_direction) {
    return 0;
  }

  int total_size = GetUnpinnedTabsTotalSize();
  if (total_size == 0) {
    return 0;
  }

  if (GetScrollDirection() == views::LayoutOrientation::kHorizontal) {
    // We should subtract the overlap between pinned tabs area and unpinned tabs
    // area
    total_size -= tabs::kHorizontalTabOverlap;
  }

  return std::max(0, total_size - GetUnpinnedTabsViewportSize());
}

void BraveTabContainer::ClampScrollOffset() {
  if (GetScrollDirection()) {
    SetScrollOffset(std::clamp(scroll_offset_, 0, GetMaxScrollOffset()));
  }
}

void BraveTabContainer::UpdateClipPathForSlotViews() {
  // We don't check scroll direction here, as UpdateClipPathForChildren() will
  // check it and it'll decide to set clip or clear clip based on the scroll
  // direction.
  const int pinned_tabs_area_boundary = GetPinnedTabsAreaBoundary();
  int tab_count = GetTabCount();
  for (int i = 0; i < tab_count; ++i) {
    Tab* tab = GetTabAtModelIndex(i);
    CHECK(tab);
    if (tab->dragging() || tab->data().pinned) {
      // Make sure there's no clip path for dragging or pinned tabs
      tab->SetClipPath({});
      continue;
    }

    UpdateClipPathForChildren(tab, pinned_tabs_area_boundary);
  }

  // Also clip group views
  for (auto& [_, group_views] : group_views_) {
    for (auto* view : std::initializer_list<views::View*>{
             group_views->header(), group_views->underline(),
             group_views->highlight(), group_views->drag_underline()}) {
      UpdateClipPathForChildren(view, pinned_tabs_area_boundary);
    }
  }
}

void BraveTabContainer::UpdateClipPathForChildren(
    views::View* view,
    int pinned_tabs_area_boundary) {
  auto direction = GetScrollDirection();
  if (!view->parent() || !direction) {
    // The |view| is detached or the scroll feature is disabled. In this case,
    // we should clear clip path so that the view is not clipped.
    view->SetClipPath({});
    return;
  }

  gfx::Rect clip_bounds;
  if (pinned_tabs_area_boundary) {
    if (direction == views::LayoutOrientation::kVertical) {
      // In case we have pinned tabs, clip unpinned tabs below pinned tab area
      clip_bounds = gfx::Rect(0, pinned_tabs_area_boundary, width(),
                              height() - pinned_tabs_area_boundary);
    } else {
      // For horizontal tabs, clip unpinned tabs to the right of pinned tab area
      clip_bounds = gfx::Rect(pinned_tabs_area_boundary, 0,
                              width() - pinned_tabs_area_boundary, height());
    }
  }

  auto get_clip_path_for_child = [this,
                                  &clip_bounds](views::View* child) -> SkPath {
    if (clip_bounds.IsEmpty()) {
      return SkPath();
    }
    gfx::Rect clip_bounds_for_child =
        views::View::ConvertRectToTarget(this, child, clip_bounds);
    return SkPath::Rect(gfx::RectToSkRect(clip_bounds_for_child));
  };

  view->SetClipPath(get_clip_path_for_child(view));
}

void BraveTabContainer::SetTabPinned(int model_index, TabPinned pinned) {
  TabContainer::SetTabPinned(model_index, pinned);

  GetTabAtModelIndex(model_index)->UpdateInsets();
  UpdatePinnedUnpinnedSeparator();
}

void BraveTabContainer::MoveTab(int from_model_index, int to_model_index) {
  // When pinning a tab requires moving it, the SetTabPinned() won't be called.
  // So we need to update insets here as well.
  TabContainer::MoveTab(from_model_index, to_model_index);
  GetTabAtModelIndex(to_model_index)->UpdateInsets();
  ClampScrollOffset();
  UpdatePinnedUnpinnedSeparator();
}

void BraveTabContainer::OnGroupContentsChanged(
    const tab_groups::TabGroupId& group) {
  TabContainer::OnGroupContentsChanged(group);

  if (!GetScrollDirection()) {
    return;
  }

  // Here, group bounds might have changed by
  // TabContainer::OnGroupContentsChanged(). We need to update the clip path
  // for the group views.
  auto& group_views = group_views_[group];
  for (auto* view : std::initializer_list<views::View*>{
           group_views->header(), group_views->underline(),
           group_views->highlight(), group_views->drag_underline()}) {
    UpdateClipPathForChildren(view, GetPinnedTabsAreaBoundary());
  }
}

void BraveTabContainer::UpdateTabGroupVisuals(tab_groups::TabGroupId group_id) {
  TabContainer::UpdateTabGroupVisuals(group_id);

  if (!GetScrollDirection()) {
    return;
  }

  // Here, group bounds might have changed by
  // TabContainer::UpdateTabGroupVisuals(). We need to update the clip path
  // for the group views. Note that |group_views_| may not contain the
  // |group_id| as per the upstream implementation.
  auto group_views = group_views_.find(group_id);
  if (group_views == group_views_.end()) {
    return;
  }

  for (auto* view : std::initializer_list<views::View*>{
           group_views->second->header(), group_views->second->underline(),
           group_views->second->highlight(),
           group_views->second->drag_underline()}) {
    UpdateClipPathForChildren(view, GetPinnedTabsAreaBoundary());
  }
}

void BraveTabContainer::UpdatePinnedUnpinnedSeparator() {
  // Can be called during the base class' ctor.
  if (!separator_) {
    return;
  }

  if (!ShouldShowVerticalTabs()) {
    separator_->SetVisible(false);
    return;
  }

  const int pinned_tab_count = layout_helper_->GetPinnedTabCount();
  const int total_tab_count = GetTabCount();

  // Only show separator if we have both pinned and unpinned tabs
  if (pinned_tab_count == 0 || pinned_tab_count == total_tab_count) {
    separator_->SetVisible(false);
    return;
  }

  // Position separator between pinned and unpinned tabs
  // GetPinnedTabsAreaBottom() gives the start of unpinned tabs.
  const int separator_y =
      GetPinnedTabsAreaBottom() - tabs::kPinnedUnpinnedSeparatorHeight;
  gfx::Rect separator_bounds(0, separator_y,
                             width() - GetScrollBarReservedWidth(),
                             tabs::kPinnedUnpinnedSeparatorHeight);
  separator_bounds.Inset(
      gfx::Insets::VH(0, tabs::kMarginForVerticalTabContainers));
  separator_->SetBoundsRect(separator_bounds);
  separator_->SetVisible(true);
}

void BraveTabContainer::OnTreeTabsEnabledChanged() {
  CHECK(base::FeatureList::IsEnabled(tabs::kBraveTreeTab));

  layout_helper_->set_use_tree_tabs(*tree_tabs_enabled_);
  if (!ShouldShowVerticalTabs()) {
    return;
  }

  InvalidateIdealBounds();
  InvalidateLayout();
}

bool BraveTabContainer::IsHorizontalScrollableTabStripEnabled() const {
  if (!base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    return false;
  }

  if (scrollable_horizontal_tab_strip_.GetPrefName().empty()) {
    // Can be null in unit test, as browser object is not available.
    return false;
  }

  return *scrollable_horizontal_tab_strip_;
}

bool BraveTabContainer::IsPinned(const Tab* tab) const {
  CHECK(tab);

  if (tab->data().pinned) {
    return true;
  }

  // Fallback: during tab insertion (StartInsertTabAnimation), SetData() has
  // not been called yet, so data().pinned is always false for newly inserted
  // tabs. Use layout_helper_'s pinned count + view model index instead.
  // This is safe because AddTabs() adds tabs to tabs_view_model_ (via
  // AddTabToViewModel -> layout_helper_->InsertTabAt) before calling
  // StartInsertTabAnimation, so GetIndexOfView(tab) returns the correct index
  // and GetPinnedTabCount() is already accurate when IsPinned() is called.
  const size_t pinned_tab_count = visibility_pass_cache_
                                      ? visibility_pass_cache_->pinned_tab_count
                                      : layout_helper_->GetPinnedTabCount();
  auto tab_index = GetTabIndex(tab);
  return tab_index && *tab_index < pinned_tab_count;
}

std::optional<size_t> BraveTabContainer::GetTabIndex(const Tab* tab) const {
  if (visibility_pass_cache_) {
    auto it = visibility_pass_cache_->tab_indices.find(tab);
    if (it == visibility_pass_cache_->tab_indices.end()) {
      return std::nullopt;
    }
    return it->second;
  }
  return tabs_view_model_.GetIndexOfView(tab);
}

bool BraveTabContainer::ShouldShowHorizontalScrollButton() const {
  // Scrollable strip behavior comes from kBraveScrollableTabStrip alone; this
  // pref only gates the scroll *buttons* in BraveHorizontalTabStripRegionView.
  if (!base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    return false;
  }
  const auto direction = GetScrollDirection();
  if (direction != views::LayoutOrientation::kHorizontal) {
    return false;
  }

  return GetMaxScrollOffset() > 0;
}

bool BraveTabContainer::CanScrollTabsStart() const {
  return GetScrollDirection() == views::LayoutOrientation::kHorizontal &&
         scroll_offset_ > 0;
}

bool BraveTabContainer::CanScrollTabsEnd() const {
  return GetScrollDirection() == views::LayoutOrientation::kHorizontal &&
         scroll_offset_ < GetMaxScrollOffset();
}

void BraveTabContainer::ScrollTabsBy(int offset) {
  if (offset == 0) {
    return;
  }

  if (!ShouldShowHorizontalScrollButton()) {
    return;
  }
  HandleScroll(offset);
}

int BraveTabContainer::GetHorizontalTabScrollStep() const {
  const int viewport = GetUnpinnedTabsViewportSize();
  return viewport / 4;
}

int BraveTabContainer::GetScrollOffsetForTesting() const {
  return scroll_offset_;
}

int BraveTabContainer::GetMaxScrollOffsetForTesting() const {
  return GetMaxScrollOffset();
}

void BraveTabContainer::SetScrollOffsetForTesting(int offset) {
  SetScrollOffset(offset);
}

BEGIN_METADATA(BraveTabContainer)
END_METADATA
