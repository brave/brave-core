/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/brave_tab_strip.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/check_op.h"
#include "base/feature_list.h"
#include "brave/browser/ui/color/brave_color_id.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/tabs/shared_pinned_tab_service.h"
#include "brave/browser/ui/tabs/shared_pinned_tab_service_factory.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/tabs/accent_color/brave_tab_accent_color_palette.h"
#include "brave/browser/ui/views/tabs/accent_color/brave_tab_accent_types.h"
#include "brave/browser/ui/views/tabs/brave_browser_tab_strip_controller.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/browser/ui/views/tabs/brave_tab_container.h"
#include "brave/browser/ui/views/tabs/brave_tab_hover_card_controller.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_observer.h"
#include "chrome/browser/ui/views/tabs/tab.h"
#include "chrome/browser/ui/views/tabs/tab_container.h"
#include "chrome/browser/ui/views/tabs/tab_slot_view.h"
#include "chrome/browser/ui/views/tabs/tab_strip_controller.h"
#include "chrome/common/pref_names.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_group.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider_key.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/view_utils.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/browser/ui/containers/container_model.h"
#include "brave/browser/ui/containers/containers_icon_generator.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/temporary_container.h"
#include "brave/components/containers/core/common/features.h"
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

BraveTabStrip::BraveTabStrip(
    std::unique_ptr<TabStripController> tab_strip_controller,
    std::unique_ptr<BraveTabHoverCardController> hover_card_controller)
    : TabStrip(std::move(tab_strip_controller),
               std::move(hover_card_controller)) {
  always_hide_close_button_.Init(
      brave_tabs::kAlwaysHideTabCloseButton,
      controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveTabStrip::OnAlwaysHideCloseButtonPrefChanged,
                          base::Unretained(this)));
  middle_click_close_tab_enabled_.Init(
      brave_tabs::kMiddleClickCloseTabEnabled,
      controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs());
  tab_min_width_mode_.Init(
      brave_tabs::kTabMinWidthMode,
      controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveTabStrip::OnTabMinWidthModePrefChanged,
                          base::Unretained(this)));
  if (base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    scrollable_horizontal_tab_strip_.Init(
        brave_tabs::kScrollableHorizontalTabStrip,
        controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs(),
        base::BindRepeating(
            &BraveTabStrip::OnScrollableHorizontalTabStripPrefChanged,
            base::Unretained(this)));
  }
  compact_horizontal_tabs_.Init(
      brave_tabs::kCompactHorizontalTabs, g_browser_process->local_state(),
      base::BindRepeating(&BraveTabStrip::OnCompactModePrefChanged,
                          base::Unretained(this)));
#if BUILDFLAG(ENABLE_CONTAINERS)
  always_use_mini_accent_icon_.Init(
      brave_tabs::kAlwaysUseMiniAccentIcon,
      controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveTabStrip::OnAlwaysUseMiniAccentIconPrefChanged,
                          base::Unretained(this)));
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
}

BraveTabStrip::~BraveTabStrip() = default;

BraveVerticalTabStripRegionView* BraveTabStrip::GetVerticalTabStripRegionView()
    const {
  if (!ShouldShowVerticalTabs()) {
    // Can happen when switching the orientation
    return nullptr;
  }

  auto* browser = GetBrowserWindowInterface();
  DCHECK(browser);
  auto* browser_view = BraveBrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view) {
    // Could be null during the start-up.
    return nullptr;
  }

  // The container and its region view could be null while closing a window.
  auto* container_view = browser_view->vertical_tab_strip_container_view();
  return container_view ? container_view->vertical_tab_strip_region_view()
                        : nullptr;
}

bool BraveTabStrip::IsVerticalTabsFloating() const {
  auto* vertical_region_view = GetVerticalTabStripRegionView();
  if (!vertical_region_view) {
    return false;
  }

  return vertical_region_view->state() ==
             BraveVerticalTabStripRegionView::State::kFloating ||
         (vertical_region_view->is_animating() &&
          vertical_region_view->last_state() ==
              BraveVerticalTabStripRegionView::State::kFloating &&
          vertical_region_view->state() ==
              BraveVerticalTabStripRegionView::State::kCollapsed);
}

bool BraveTabStrip::IsVerticalTabsAnimatingButNotFinalState() const {
  auto* vertical_region_view = GetVerticalTabStripRegionView();
  if (!vertical_region_view) {
    return false;
  }

  return (vertical_region_view->width_animation().is_animating() &&
          vertical_region_view->width_animation().GetCurrentValue() != 0 &&
          vertical_region_view->width_animation().GetCurrentValue() != 1);
}

bool BraveTabStrip::CanPaintThrobberToLayer() const {
  if (static_cast<BraveTabContainer*>(tab_container_)->GetScrollDirection()) {
    // Don't allow throbber to be painted to layer. When tabs are scrollable,
    // a tab could be out of the viewport. Otherwise, throbber would be
    // painted even when the tab is not in the viewport.
    return false;
  }

  return TabStrip::CanPaintThrobberToLayer();
}

bool BraveTabStrip::CanCloseTabViaMiddleButtonClick() const {
  return *middle_click_close_tab_enabled_;
}

void BraveTabStrip::AddTabToGroup(std::optional<tab_groups::TabGroupId> group,
                                  int model_index) {
  TabStrip::AddTabToGroup(group, model_index);

  if (!base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    return;
  }

  std::optional<tree_tab::TreeTabNodeId> node_id;
  if (group.has_value()) {
    auto* brave_controller =
        static_cast<BraveBrowserTabStripController*>(controller());
    if (const auto* id = brave_controller->GetTreeTabNodeIdForGroup(*group)) {
      node_id = *id;
    }
  }
  tab_at(model_index)->set_tree_tab_node(node_id);
}

void BraveTabStrip::OnTabPinnedStateChanged(int model_index, bool is_pinned) {
  TabStrip::OnTabPinnedStateChanged(model_index, is_pinned);
  OnPinnedStateChanged(model_index, is_pinned);
}

void BraveTabStrip::ShowHover(Tab* tab, TabStyle::ShowHoverStyle style) {
  // Chromium asks hover style to all split tabs but we only set hover style
  // to hovered tab.
  tab->ShowHover(style);
}

void BraveTabStrip::HideHover(Tab* tab, TabStyle::HideHoverStyle style) {
  // See the comment of ShowHover().
  tab->HideHover(style);
}

void BraveTabStrip::UpdateHoverCard(HoverCardAnchorTarget* anchor_target,
                                    HoverCardUpdateType update_type) {
  if (brave_tabs::AreTooltipsEnabled(
          controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs())) {
    return;
  }
  TabStrip::UpdateHoverCard(anchor_target, update_type);
}

void BraveTabStrip::MaybeStartDrag(TabSlotView* source,
                                   const ui::LocatedEvent& event,
                                   ui::ListSelectionModel original_selection) {
  if (ShouldShowVerticalTabs()) {
    // When it's vertical tab strip, all the dragged tabs are either pinned or
    // unpinned.
    const bool source_is_pinned =
        source->GetTabSlotViewType() == TabSlotView::ViewType::kTab &&
        static_cast<Tab*>(source)->data().pinned;
    for (size_t index : original_selection.selected_indices()) {
      if (controller_->IsTabPinned(index) != source_is_pinned) {
        return;
      }
    }
  }

  if (base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    // When source tab is bound for dummy web contents for a shared pinned tab,
    // we shouldn't kick off drag-and-drop session as the web contents will be
    // replaced soon.
    if (source->GetTabSlotViewType() == TabSlotView::ViewType::kTab &&
        static_cast<Tab*>(source)->data().pinned) {
      auto index = GetModelIndexOf(source).value();
      auto* browser = controller_->GetBrowserWindowInterface();
      DCHECK(browser);

      auto* shared_pinned_tab_service =
          SharedPinnedTabServiceFactory::GetForProfile(browser->GetProfile());
      if (shared_pinned_tab_service &&
          shared_pinned_tab_service->IsDummyContents(
              browser->GetTabStripModel()->GetWebContentsAt(index))) {
        return;
      }
    }
  }

  TabStrip::MaybeStartDrag(source, event, original_selection);
}

void BraveTabStrip::ViewHierarchyChanged(
    const views::ViewHierarchyChangedDetails& details) {
  TabStrip::ViewHierarchyChanged(details);

  // When entering and exiting Focus Mode, the tab strip can be reparented
  // without AddedToWidget() invoked. In order to call UpdateOrientation() in
  // these cases, we use `ViewHierarchyChanged` to observe the reparenting.
  // Additions to an unattached hierarchy are ignored because the tab container
  // isn't created until the tab strip is initialized, which can happen after
  // the tab strip is added.
  if (!details.is_add || !details.child->Contains(this) || !GetWidget()) {
    return;
  }

  if (BrowserView::GetBrowserViewForBrowser(GetBrowserWindowInterface())) {
    UpdateOrientation();
  } else {
    // BrowserView may not be bound to the browser yet during window creation.
    orientation_update_timer_.Start(FROM_HERE, base::TimeDelta(), this,
                                    &BraveTabStrip::UpdateOrientation);
  }
}

bool BraveTabStrip::ShouldAlwaysHideCloseButton() const {
  return *always_hide_close_button_;
}

int BraveTabStrip::GetTreeHeight(const tree_tab::TreeTabNodeId& id) const {
  return static_cast<BraveBrowserTabStripController*>(controller_.get())
      ->GetTreeHeight(id);
}

const tabs::TreeTabNode* BraveTabStrip::GetTreeTabNode(
    const tree_tab::TreeTabNodeId& id) const {
  return static_cast<BraveBrowserTabStripController*>(controller_.get())
      ->GetTreeTabNode(id);
}

void BraveTabStrip::SetTreeTabNodeCollapsed(const tree_tab::TreeTabNodeId& id,
                                            bool collapsed) {
  static_cast<BraveBrowserTabStripController*>(controller_.get())
      ->SetTreeTabNodeCollapsed(id, collapsed);
}

bool BraveTabStrip::IsInCollapsedTreeTabNode(
    const tree_tab::TreeTabNodeId& id) const {
  return static_cast<BraveBrowserTabStripController*>(controller_.get())
      ->IsInCollapsedTreeTabNode(id);
}

bool BraveTabStrip::ShouldShowPinnedTabsInGrid() const {
  // Basically we don't want to layout pinned tabs in grid when vertical tabs
  // are floating. Otherwise, pinned tabs would jump to the top of tab strip
  // when mouse hovers over the pinned tabs, and requires extra mouse movement
  // to reach the desired tab.
  bool should_layout_pinned_tabs_in_grid = !IsVerticalTabsFloating();

  if (!should_layout_pinned_tabs_in_grid &&
      base::FeatureList::IsEnabled(tabs::kBraveVerticalTabHideCompletely)) {
    // Even when in floating mode, we layout pinned tabs in a grid when
    // "Hide Completely When Collapsed" is enabled. In this case, pinned tabs
    // are not visible at all, so we don't need to care about the jumping issue.
    should_layout_pinned_tabs_in_grid =
        controller_->GetBrowserWindowInterface()
            ->GetProfile()
            ->GetPrefs()
            ->GetBoolean(prefs::kVerticalTabsHideCompletelyWhenCollapsed);
  }

  return should_layout_pinned_tabs_in_grid;
}

void BraveTabStrip::UpdateOrientation() {
  // When upstream's vertical tabs feature is active, TabStrip::Initialize() is
  // never called and `tab_container_` remains null. SetAvailableWidthCallback
  // requires a non-null `tab_container_`.
  if (auto* vtc = VerticalTabController::From(GetBrowserWindowInterface());
      !vtc || !vtc->SupportsBraveVerticalTabs()) {
    return;
  }

  if (!BrowserView::GetBrowserViewForBrowser(GetBrowserWindowInterface())) {
    return;
  }

  if (auto* vertical_region_view = GetVerticalTabStripRegionView()) {
    SetAvailableWidthCallback(base::BindRepeating(
        &BraveVerticalTabStripRegionView::GetAvailableWidthForTabContainer,
        base::Unretained(vertical_region_view)));
  } else {
    SetAvailableWidthCallback(base::NullCallback());
  }

  if (const auto active_index = GetActiveIndex(); active_index) {
    // Update the active tab's shadow state for the new orientation.
    tab_at(active_index.value())->ActiveStateChanged();
  }

  // Group headers size and style their chips per orientation, and only do so
  // when their visuals change.
  if (auto* tab_container = GetBraveTabContainer()) {
    tab_container->RefreshGroupHeaderVisuals();
  }

  // Lay out tabs for the current orientation immediately.
  DeprecatedLayoutImmediately();
}

bool BraveTabStrip::ShouldShowVerticalTabs() const {
  auto* vtc = VerticalTabController::From(GetBrowserWindowInterface());
  return vtc && vtc->ShouldShowBraveVerticalTabs();
}

void BraveTabStrip::OnAlwaysHideCloseButtonPrefChanged() {
  // Invalidate layout of all tabs to update close button visibility.
  // The visibility of close button is updated in Tab::Layout().
  for (int i = 0; i < GetTabCount(); ++i) {
    tab_at(i)->InvalidateLayout();
  }
}

void BraveTabStrip::OnTabMinWidthModePrefChanged() {
  InvalidateTabContainerLayout();
}

void BraveTabStrip::OnScrollableHorizontalTabStripPrefChanged() {
  InvalidateTabContainerLayout();
}

void BraveTabStrip::OnCompactModePrefChanged() {
  if (auto* tab_container = GetBraveTabContainer()) {
    tab_container->RefreshGroupHeaderVisuals();
  }
  InvalidateTabContainerLayout();
  PreferredSizeChanged();
}

#if BUILDFLAG(ENABLE_CONTAINERS)
void BraveTabStrip::OnAlwaysUseMiniAccentIconPrefChanged() {
  // Invalidate layout of all tabs to update accent icon size.
  // The size of the accent icon is determined in Tab::Layout().
  for (int i = 0; i < GetTabCount(); ++i) {
    auto* tab = tab_at(i);
    tab->InvalidateLayout();
    tab->SchedulePaint();
  }

  // We need to invalidate the ideal bounds of the tab container so that it
  // doesn't skip the layout.
  if (auto* tab_container = GetBraveTabContainer()) {
    tab_container->InvalidateIdealBounds();
  }
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

brave_tabs::TabMinWidthMode BraveTabStrip::GetTabMinWidthMode() const {
  const PrefService* prefs =
      controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs();
  if (!brave_tabs::IsScrollableHorizontalTabStripEnabled(prefs)) {
    return brave_tabs::TabMinWidthMode::kDefault;
  }
  return static_cast<brave_tabs::TabMinWidthMode>(
      tab_min_width_mode_.GetValue());
}

bool BraveTabStrip::IsHorizontalScrollingEnabled() const {
  return brave_tabs::IsScrollableHorizontalTabStripEnabled(
      controller_->GetBrowserWindowInterface()->GetProfile()->GetPrefs());
}

TabContainer* BraveTabStrip::GetTabContainerForTesting() {
  return tab_container_.get();  // IN-TEST
}

BraveTabContainer* BraveTabStrip::GetBraveTabContainer() {
  return views::AsViewClass<BraveTabContainer>(tab_container_.get());
}

int BraveTabStrip::GetScrollBarReservedWidth() {
  auto* tab_container = GetBraveTabContainer();
  return tab_container ? tab_container->GetScrollBarReservedWidth() : 0;
}

void BraveTabStrip::InvalidateTabContainerLayout() {
  tab_container_->InvalidateIdealBounds();
  tab_container_->InvalidateLayout();
}

bool BraveTabStrip::ShouldPaintTabAccent(const Tab* tab) const {
#if BUILDFLAG(ENABLE_CONTAINERS)
  if (!base::FeatureList::IsEnabled(containers::features::kContainers)) {
    return false;
  }

  return IsTabInContainer(tab);
#else
  return false;
#endif
}

std::optional<TabAccentColors> BraveTabStrip::GetTabAccentColors(
    const Tab* tab) const {
#if BUILDFLAG(ENABLE_CONTAINERS)
  auto container_model = GetContainerModelForTab(tab);
  if (!container_model.has_value()) {
    return std::nullopt;
  }

  const bool is_dark =
      GetWidget() &&
      GetWidget()->GetColorMode() == ui::ColorProviderKey::ColorMode::kDark;
  return accent_color::GetTabAccentColors(
      {
          .container_color = container_model->background_color(),
          .is_dark = is_dark,
          .is_pinned = tab->data().pinned,
          .state = tab->IsActive()
                       ? accent_color::TabAccentColorsParams::State::kActive
                   : tab->mouse_hovered()
                       ? accent_color::TabAccentColorsParams::State::kHovered
                       : accent_color::TabAccentColorsParams::State::kInactive,
      },
      GetColorProvider());
#else
  return std::nullopt;
#endif
}

ui::ImageModel BraveTabStrip::GetTabAccentIcon(const Tab* tab) const {
#if BUILDFLAG(ENABLE_CONTAINERS)
  auto accent_colors = GetTabAccentColors(tab);
  if (!accent_colors.has_value()) {
    return ui::ImageModel();
  }

  auto container_model = GetContainerModelForTab(tab);
  if (!container_model.has_value()) {
    return ui::ImageModel();
  }

  const auto& container = container_model->container();
  auto* widget = GetWidget();
  const float scale_factor =
      widget ? widget->GetCompositor()->device_scale_factor() : 1.0f;

  return ui::ImageModel::FromImageSkia(
      containers::GenerateContainerForegroundIcon(
          container->id, container->icon, 16, scale_factor,
          accent_colors->icon_color));
#else
  return ui::ImageModel();
#endif
}

bool BraveTabStrip::ShouldAlwaysShowMiniTabAccent() const {
#if BUILDFLAG(ENABLE_CONTAINERS)
  return *always_use_mini_accent_icon_;
#else
  return false;
#endif
}

#if BUILDFLAG(ENABLE_CONTAINERS)
bool BraveTabStrip::IsTabInContainer(const Tab* tab) const {
  CHECK(base::FeatureList::IsEnabled(containers::features::kContainers));

  return !GetContainerIdForTab(tab).empty();
}

std::string BraveTabStrip::GetContainerIdForTab(const Tab* tab) const {
  CHECK(base::FeatureList::IsEnabled(containers::features::kContainers));

  auto index = GetModelIndexOf(tab);
  if (!index) {
    // This can happen on shut-down.
    return std::string();
  }

  auto* contents =
      GetBrowserWindowInterface()->GetTabStripModel()->GetWebContentsAt(
          index.value());
  CHECK(contents);

  return containers::GetContainerIdForWebContents(contents);
}

std::optional<containers::ContainerModel>
BraveTabStrip::GetContainerModelForTab(const Tab* tab) const {
  CHECK(base::FeatureList::IsEnabled(containers::features::kContainers));

  CHECK(IsTabInContainer(tab));
  auto container_id = GetContainerIdForTab(tab);
  CHECK(!container_id.empty());

  auto* profile = GetBrowserWindowInterface()->GetProfile();
  CHECK(profile);

  auto* service = ContainersServiceFactory::GetForProfile(profile);
  if (!service) {
    return std::nullopt;
  }

  auto* widget = GetWidget();
  const float scale_factor =
      widget ? widget->GetCompositor()->device_scale_factor() : 1.0f;
  return containers::GetRuntimeContainerModel(*service, container_id,
                                              scale_factor);
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

void BraveTabStrip::OnPinnedStateChanged(int model_index,
                                         bool new_pinned_state) {
  if (!base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    return;
  }

  // In case moving a tab from a group to pinned, we need to clear the
  // tree-tab-node UI state. There is no dedicated notification when pinning
  // from a group.
  if (new_pinned_state) {
    tab_at(model_index)->set_tree_tab_node(std::nullopt);
  }
}

BEGIN_METADATA(BraveTabStrip)
END_METADATA
