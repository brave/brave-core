/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/frame/brave_tab_strip_region_view.h"

#include <memory>
#include <optional>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/toolbars_small_icons.h"
#include "brave/browser/ui/views/tabs/brave_tab_container.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "brave/browser/ui/views/workspaces/workspace_button_text.h"
#include "brave/browser/ui/views/workspaces/workspaces_bubble_controller.h"
#include "brave/browser/workspaces/features.h"
#include "brave/browser/workspaces/workspace_service.h"
#include "brave/browser/workspaces/workspace_service_factory.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_combo_button.h"
#include "chrome/browser/ui/views/tabs/tab_strip_control_button.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/events/event.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/button_controller.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/layout/layout_manager.h"
#include "ui/views/repeat_controller.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_hierarchy_changed_details.h"
#include "ui/views/view_utils.h"

namespace {

// Toolbar button which has the Spaces icon and then a label for the space name.
// TabStripControlButton sizes itself to a fixed square and ignores its label,
// so a workspace name set on it would otherwise never be given room to draw.
class WorkspacesTabStripButton : public TabStripControlButton {
  METADATA_HEADER(WorkspacesTabStripButton, TabStripControlButton)

 public:
  using TabStripControlButton::TabStripControlButton;
  ~WorkspacesTabStripButton() override = default;

  // TabStripControlButton:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    gfx::Size size =
        TabStripControlButton::CalculatePreferredSize(available_size);
    if (GetText().empty()) {
      return size;
    }
    // Measured by hand rather than through GetLayoutManager(): this button
    // keeps LabelButton's DelegatingLayoutManager, which does not report the
    // label width here and collapses the button to the bare icon.
    size.Enlarge(label()->GetPreferredSize(views::SizeBounds()).width() +
                     GetImageLabelSpacing(),
                 0);
    return size;
  }
};

BEGIN_METADATA(WorkspacesTabStripButton)
END_METADATA

// Pattern from ui/views/controls/scrollbar/scroll_bar_button.h (scroll bar
// line/page repeat). Uses kOnPress so the primary action is not fired again on
// release.
class BraveTabStripScrollButton : public TabStripControlButton {
  METADATA_HEADER(BraveTabStripScrollButton, TabStripControlButton)

 public:
  BraveTabStripScrollButton(BrowserWindowInterface* browser_window_interface,
                            base::RepeatingClosure scroll_action,
                            const gfx::VectorIcon& icon);

  BraveTabStripScrollButton(const BraveTabStripScrollButton&) = delete;
  BraveTabStripScrollButton& operator=(const BraveTabStripScrollButton&) =
      delete;

  ~BraveTabStripScrollButton() override;

  bool IsRepeatingForTesting() const;

  // TabStripControlButton:
  void UpdateIcon() override;
  bool OnMousePressed(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;
  void OnMouseCaptureLost() override;
  void OnGestureEvent(ui::GestureEvent* event) override;
  void StateChanged(ButtonState old_state) override;

 private:
  void OnRepeaterFired();

  base::RepeatingClosure scroll_action_;
  views::RepeatController repeater_;
  raw_ref<const gfx::VectorIcon> icon_;
};

BraveTabStripScrollButton::BraveTabStripScrollButton(
    BrowserWindowInterface* browser_window_interface,
    base::RepeatingClosure scroll_action,
    const gfx::VectorIcon& icon)
    : TabStripControlButton(browser_window_interface,
                            views::Button::PressedCallback(scroll_action),
                            icon,
                            Edge::kNone,
                            Edge::kNone),
      scroll_action_(std::move(scroll_action)),
      repeater_(base::BindRepeating(&BraveTabStripScrollButton::OnRepeaterFired,
                                    base::Unretained(this))),
      icon_(icon) {
  button_controller()->set_notify_action(
      views::ButtonController::NotifyAction::kOnPress);
}

BraveTabStripScrollButton::~BraveTabStripScrollButton() {
  repeater_.Stop();
}

bool BraveTabStripScrollButton::IsRepeatingForTesting() const {
  return repeater_.timer_for_testing().IsRunning();  // IN-TEST
}

void BraveTabStripScrollButton::OnRepeaterFired() {
  scroll_action_.Run();
}

void BraveTabStripScrollButton::UpdateIcon() {
  TabStripControlButton::UpdateIcon();

  auto* cp = GetColorProvider();
  CHECK(cp);

  SetImageModel(STATE_DISABLED,
                ui::ImageModel::FromVectorIcon(
                    icon_.get(),
                    cp->GetColor(kColorNewTabButtonCRForegroundFrameInactive),
                    brave::GetToolbarsIconSize().value_or(16)));
}

bool BraveTabStripScrollButton::OnMousePressed(const ui::MouseEvent& event) {
  const bool result = TabStripControlButton::OnMousePressed(event);
  if (GetState() != views::Button::STATE_DISABLED &&
      event.IsOnlyLeftMouseButton()) {
    repeater_.Start();
  }
  return result;
}

void BraveTabStripScrollButton::OnMouseReleased(const ui::MouseEvent& event) {
  repeater_.Stop();
  TabStripControlButton::OnMouseReleased(event);
}

void BraveTabStripScrollButton::OnMouseCaptureLost() {
  repeater_.Stop();
  TabStripControlButton::OnMouseCaptureLost();
}

void BraveTabStripScrollButton::OnGestureEvent(ui::GestureEvent* event) {
  if (GetState() == views::Button::STATE_DISABLED) {
    TabStripControlButton::OnGestureEvent(event);
    return;
  }

  if (event->type() == ui::EventType::kGestureTapDown) {
    TabStripControlButton::OnGestureEvent(event);
    if (GetState() == views::Button::STATE_PRESSED) {
      scroll_action_.Run();
      repeater_.Start();
    }
    event->SetHandled();
    return;
  }

  if (event->type() == ui::EventType::kGestureLongPress) {
    return;
  }

  repeater_.Stop();

  if (event->type() == ui::EventType::kGestureTap) {
    SetState(views::Button::STATE_HOVERED);
    event->SetHandled();
    return;
  }

  TabStripControlButton::OnGestureEvent(event);
}

void BraveTabStripScrollButton::StateChanged(ButtonState old_state) {
  TabStripControlButton::StateChanged(old_state);
  if (GetState() == views::Button::STATE_DISABLED) {
    repeater_.Stop();
    views::InkDrop::Get(this)->SetMode(views::InkDropHost::InkDropMode::OFF);
  } else {
    views::InkDrop::Get(this)->SetMode(views::InkDropHost::InkDropMode::ON);
  }
}

BEGIN_METADATA(BraveTabStripScrollButton)
END_METADATA

#if BUILDFLAG(IS_LINUX)
ui::DropTargetEvent ConvertRootLocation(views::View* view,
                                        const ui::DropTargetEvent& event) {
  ui::DropTargetEvent converted_event = event;
  auto root_location = event.location();
  views::View::ConvertPointToScreen(view, &root_location);
  converted_event.set_root_location(root_location);
  return converted_event;
}
#endif

std::optional<gfx::Insets> GetInsetsProperty(
    const views::View* view,
    const ui::ClassProperty<gfx::Insets*>* key) {
  if (!view) {
    return std::nullopt;
  }
  if (const gfx::Insets* insets = view->GetProperty(key)) {
    return *insets;
  }
  return std::nullopt;
}

}  // namespace

std::unique_ptr<TabStripRegionView> CreateBraveHorizontalTabStripRegionView(
    BrowserView* browser_view) {
  return std::make_unique<BraveHorizontalTabStripRegionView>(browser_view);
}

BraveHorizontalTabStripRegionView::~BraveHorizontalTabStripRegionView() =
    default;

bool BraveHorizontalTabStripRegionView::IsRepeatingEventForTesting(
    TabStripControlButton* button) {
  return static_cast<BraveTabStripScrollButton*>(button)
      ->IsRepeatingForTesting();  // IN-TEST
}

void BraveHorizontalTabStripRegionView::CreateScrollButtonsIfNeeded() {
  if (!base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    return;
  }

  if (HaveScrollButtons()) {
    return;
  }
  auto* bwi = tab_strip_->GetBrowserWindowInterface();
  CHECK(bwi);

  const std::optional<size_t> strip_idx = GetIndexOf(tab_strip_);
  CHECK(strip_idx.has_value());

  // Child order for FlexLayout: leading scroll, tab strip, trailing scroll,
  // then (via base layout) new tab button after the strip cluster.
  tab_scroll_next_button_ = AddChildViewAt(
      std::make_unique<BraveTabStripScrollButton>(
          bwi,
          base::BindRepeating(
              &BraveHorizontalTabStripRegionView::OnScrollNextPressed,
              weak_factory_.GetWeakPtr()),
          vector_icons::kForwardArrowOldIcon),
      strip_idx.value() + 1);
  tab_scroll_previous_button_ = AddChildViewAt(
      std::make_unique<BraveTabStripScrollButton>(
          bwi,
          base::BindRepeating(
              &BraveHorizontalTabStripRegionView::OnScrollPreviousPressed,
              weak_factory_.GetWeakPtr()),
          vector_icons::kBackArrowOldIcon),
      strip_idx.value());

  tab_scroll_previous_button_->SetProperty(views::kCrossAxisAlignmentKey,
                                           views::LayoutAlignment::kCenter);
  tab_scroll_next_button_->SetProperty(views::kCrossAxisAlignmentKey,
                                       views::LayoutAlignment::kCenter);
  tab_scroll_previous_button_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kPreferred,
                               views::MaximumFlexSizeRule::kPreferred));
  tab_scroll_next_button_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kPreferred,
                               views::MaximumFlexSizeRule::kPreferred));

  // Back/forward arrows are horizontal; mirror when the UI is RTL (see
  // views::ImageButton for the same pattern).
  tab_scroll_previous_button_->SetFlipCanvasOnPaintForRTLUI(true);
  tab_scroll_next_button_->SetFlipCanvasOnPaintForRTLUI(true);

  tab_scroll_previous_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_ACCNAME_TAB_SCROLL_LEADING));
  tab_scroll_next_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_ACCNAME_TAB_SCROLL_TRAILING));
  tab_scroll_previous_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_ACCNAME_TAB_SCROLL_LEADING));
  tab_scroll_next_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_ACCNAME_TAB_SCROLL_TRAILING));

  tab_scroll_previous_button_->SetVisible(false);
  tab_scroll_next_button_->SetVisible(false);
}

void BraveHorizontalTabStripRegionView::CreateWorkspaceButtonIfNeeded() {
  // Only show the spaces button if the feature is enabled and this is a regular
  // browser window (not private, not PWA/popup/PIP/etc).
  if (!base::FeatureList::IsEnabled(features::kWorkspaces)) {
    return;
  }

  auto* bwi = tab_strip_->GetBrowserWindowInterface();
  if (bwi->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
      bwi->GetProfile()->IsOffTheRecord()) {
    return;
  }
  // The button only shows what the service knows, so without one there is
  // nothing for it to do. Checked here so the label code can rely on it.
  auto* service = WorkspaceServiceFactory::GetForProfile(bwi->GetProfile());
  if (!service) {
    return;
  }

  // Insert before the tab strip so the button appears at the left edge of the
  // tab area, before the first tab.
  const std::optional<size_t> strip_idx = GetIndexOf(tab_strip_);
  CHECK(strip_idx.has_value());
  workspaces_button_ = AddChildViewAt(
      std::make_unique<WorkspacesTabStripButton>(
          bwi,
          base::BindRepeating(
              &BraveHorizontalTabStripRegionView::OnWorkspacesButtonPressed,
              weak_factory_.GetWeakPtr()),
          kLeoSpacesIcon),
      strip_idx.value());
  workspaces_button_->SetProperty(views::kCrossAxisAlignmentKey,
                                  views::LayoutAlignment::kCenter);
  workspaces_button_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kPreferred,
                               views::MaximumFlexSizeRule::kPreferred));
  workspaces_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_ACCNAME_WORKSPACES_BUTTON));

  workspaces_changed_subscription_ =
      service->RegisterWorkspacesChanged(base::BindRepeating(
          &BraveHorizontalTabStripRegionView::UpdateWorkspaceButtonLabel,
          base::Unretained(this)));
  UpdateWorkspaceButtonLabel();
}

void BraveHorizontalTabStripRegionView::UpdateWorkspaceButtonLabel() {
  if (!workspaces_button_) {
    return;
  }
  auto* bwi = tab_strip_->GetBrowserWindowInterface();
  // The button is only created when the service exists.
  auto* service = WorkspaceServiceFactory::GetForProfile(bwi->GetProfile());
  CHECK(service);
  const WorkspaceButtonText text = GetWorkspaceButtonText(
      service->GetWorkspaceNameForWindow(bwi->GetSessionID()));
  workspaces_button_->SetText(text.label);
  workspaces_button_->SetTooltipText(text.tooltip);
}

void BraveHorizontalTabStripRegionView::
    OnShowHorizontalTabScrollButtonsChanged() {
  InvalidateLayout();
}

void BraveHorizontalTabStripRegionView::UpdateScrollButtonsVisibility() {
  if (!HaveScrollButtons()) {
    return;
  }
  const bool show = ShouldShowHorizontalScrollButton();
  tab_scroll_previous_button_->SetVisible(show);
  tab_scroll_next_button_->SetVisible(show);
  if (show) {
    auto* strip = views::AsViewClass<BraveTabStrip>(tab_strip_);
    CHECK(strip);
    BraveTabContainer* container = strip->GetBraveTabContainer();
    CHECK(container);
    tab_scroll_previous_button_->SetEnabled(container->CanScrollTabsStart());
    tab_scroll_next_button_->SetEnabled(container->CanScrollTabsEnd());
  }
}

void BraveHorizontalTabStripRegionView::OnScrollPreviousPressed() {
  auto* strip = views::AsViewClass<BraveTabStrip>(tab_strip_);
  CHECK(strip);
  BraveTabContainer* container = strip->GetBraveTabContainer();
  CHECK(container);
  container->ScrollTabsBy(container->GetHorizontalTabScrollStep());
}

void BraveHorizontalTabStripRegionView::OnScrollNextPressed() {
  auto* strip = views::AsViewClass<BraveTabStrip>(tab_strip_);
  CHECK(strip);
  BraveTabContainer* container = strip->GetBraveTabContainer();
  CHECK(container);
  container->ScrollTabsBy(-container->GetHorizontalTabScrollStep());
}

bool BraveHorizontalTabStripRegionView::HaveScrollButtons() const {
  return tab_scroll_previous_button_ && tab_scroll_next_button_;
}

bool BraveHorizontalTabStripRegionView::ShouldShowHorizontalScrollButton()
    const {
  if (!HaveScrollButtons()) {
    return false;
  }

  auto* strip = views::AsViewClass<BraveTabStrip>(tab_strip_);
  CHECK(strip);
  BraveTabContainer* container = strip->GetBraveTabContainer();
  if (!container) {
    // Can be null if the container isn't yet created.
    return false;
  }
  return container->ShouldShowHorizontalScrollButton() &&
         *show_horizontal_tab_scroll_buttons_;
}

void BraveHorizontalTabStripRegionView::OnWorkspacesButtonPressed() {
  auto* bwi = tab_strip_->GetBrowserWindowInterface();
  auto* controller = WorkspacesBubbleController::From(bwi);
  CHECK(controller);
  controller->ShowBubble(workspaces_button_, bwi);
}

views::View::Views BraveHorizontalTabStripRegionView::GetChildrenInZOrder() {
  views::View::Views order =
      HorizontalTabStripRegionView::GetChildrenInZOrder();

  if (HaveScrollButtons()) {
    for (auto& scroll_button :
         {tab_scroll_previous_button_, tab_scroll_next_button_}) {
      order.push_back(scroll_button.get());
    }
  }

  // combo_button_ is repositioned to the trailing edge (see Layout) where it
  // overlaps reserved_grab_handle_space_, which upstream stacks above it.
  // Without this, the grab handle becomes the event target and swallows clicks.
  if (combo_button_) {
    std::erase(order, combo_button_.get());
    order.push_back(combo_button_.get());
  }
  if (workspaces_button_) {
    order.push_back(workspaces_button_.get());
  }

  return order;
}

void BraveHorizontalTabStripRegionView::ViewHierarchyChanged(
    const views::ViewHierarchyChangedDetails& details) {
  HorizontalTabStripRegionView::ViewHierarchyChanged(details);

  if (!base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    return;
  }

  if (details.is_add &&
      details.child->GetClassName() == BraveTabContainer::kViewClassName) {
    BraveTabContainer* container =
        views::AsViewClass<BraveTabContainer>(details.child);
    CHECK(container);
    horizontal_scroll_offset_changed_subscription_ =
        container->RegisterHorizontalScrollOffsetChangedCallback(
            base::BindRepeating(&BraveHorizontalTabStripRegionView::
                                    UpdateScrollButtonsVisibility,
                                weak_factory_.GetWeakPtr()));
  }
}

void BraveHorizontalTabStripRegionView::Layout(PassKey) {
  auto* widget = GetWidget();
  if (!widget || widget->IsClosed()) {
    return;
  }

  UpdateScrollButtonsVisibility();
  UpdateTabStripMargin();

  if (!VerticalTabController::From(tab_strip_->GetBrowserWindowInterface())
           ->ShouldShowBraveVerticalTabs()) {
    if (workspaces_button_) {
      workspaces_button_->SetVisible(true);
    }
    LayoutSuperclass<HorizontalTabStripRegionView>(this);
    // After layout, scroll button's visibility may need to be updated based on
    // the overflow state of tab container. In this case, schedule layout.
    if (HaveScrollButtons() && ShouldShowHorizontalScrollButton() !=
                                   tab_scroll_next_button_->GetVisible()) {
      UpdateScrollButtonsVisibility();
      UpdateTabStripMargin();
      LayoutSuperclass<HorizontalTabStripRegionView>(this);
    }

    // NTB is ignored by flex (`kViewIgnoredByLayoutKey`) and positioned
    // manually by `HorizontalTabStripRegionView::Layout` relative to the tab
    // strip edge.
    if (new_tab_button_) {
      auto* anchor =
          tab_scroll_next_button_ && tab_scroll_next_button_->GetVisible()
              ? static_cast<views::View*>(tab_scroll_next_button_.get())
              : static_cast<views::View*>(tab_strip_.get());
      const int x = anchor->bounds().right() +
                    GetLayoutConstant(LayoutConstant::kTabStripPadding);
      new_tab_button_->SetBoundsRect(
          gfx::Rect(gfx::Point(x, 0), new_tab_button_->GetPreferredSize()));
    }

    // Upstream positions combo_button_ at the leading edge via
    // AdjustViewBoundsRect. Move it to the trailing edge so it appears as the
    // first caption button (immediately left of minimize/maximize/close).
    if (combo_button_) {
      combo_button_->SetVisible(true);
      int right_edge = width();

#if BUILDFLAG(IS_MAC)
      // On macOS, button is attached to the edge of window as it's
      // last view. On Win/Linux, there are caption buttons right side of it
      // and they have sufficient padding.
      right_edge -= 10;
#endif
      const gfx::Size combo_size = combo_button_->GetPreferredSize();
      combo_button_->SetBoundsRect(gfx::Rect(
          gfx::Point(right_edge - combo_size.width(), GetInsets().top()),
          combo_size));
    }

    return;
  }

  // in vertical tabs mode, the combo button is repurposed away, so hide it.
  if (combo_button_) {
    combo_button_->SetVisible(false);
  }

  // workspaces not implemented for vertical tabs yet.
  // see https://github.com/brave/brave-browser/issues/56728
  if (workspaces_button_) {
    workspaces_button_->SetVisible(false);
  }

  // in vertical tabs mode, we make tab strip's height is the same with this
  // view's height to avoid extra gaps.
  tab_strip_->SetBoundsRect(gfx::Rect(0, 0, width(), height()));
}

void BraveHorizontalTabStripRegionView::UpdateTabStripMargin() {
  // FlexLayout doesn't observe margin property changes and caches its layout
  // per host size, so remember the current margins to tell below whether the
  // cached flex allocation became stale.
  const auto old_tab_strip_margins =
      GetInsetsProperty(tab_strip_, views::kMarginsKey);
  const auto old_scroll_button_margins =
      GetInsetsProperty(tab_scroll_next_button_, views::kMarginsKey);

  HorizontalTabStripRegionView::UpdateTabStripMargin();

  BrowserWindowInterface* browser_window_interface =
      tab_strip_->GetBrowserWindowInterface();
  bool vertical_tabs = VerticalTabController::From(browser_window_interface)
                           ->ShouldShowBraveVerticalTabs();

  gfx::Insets margins;

  // In horizontal mode, take the current right margin. It is required so that
  // the new tab button will not be covered by the frame grab handle. Also
  // reserve space for combo_button_ which is repositioned to the trailing edge.
  if (!vertical_tabs) {
    int right = 0;
    if (auto* current = tab_strip_->GetProperty(views::kMarginsKey)) {
      right = current->right();
    }
    if (combo_button_) {
      right += combo_button_->GetPreferredSize().width() +
               GetLayoutConstant(LayoutConstant::kTabStripPadding);
    }
    margins.set_right(right);
  }

  // Ensure that the correct amount of left margin is applied to the tabstrip.
  // When we are in a fullscreen/condensed mode, we want the tabstrip to meet
  // the frame edge so that the leftmost tab can be selected at the edge of the
  // screen.
  BrowserView* browser_view =
      BrowserView::GetBrowserViewForBrowser(browser_window_interface);
  BrowserFrameView* browser_frame_view =
      browser_view ? browser_view->browser_widget()->GetFrameView() : nullptr;
  bool is_frame_condensed =
      browser_frame_view && browser_frame_view->IsFrameCondensed();
  if (!is_frame_condensed && !vertical_tabs) {
    margins.set_left(tabs::GetHorizontalTabStripLeftMargin());
  } else {
    margins.set_left(0);
  }

  // Keep the invalidation inside the tab strip. This runs from Layout(), and an
  // invalidation that reaches BrowserView re-dirties the whole widget for the
  // next frame.
  tab_strip_->SetProperty(views::kMarginsKey, margins);
  tab_strip_->InvalidateLayout(/*avoid_propagate_during_layout*/ true);

  // This will move the right margin to the trailing scroll button when it is
  // visible. So this should be called after the right margin for tab strip is
  // set.
  UpdateTrailingScrollButtonMargin(vertical_tabs);

  // Recompute flex allocations only when the margins actually changed. This
  // only drops the layout manager's cache; it doesn't invalidate the containing
  // window again during layout.
  if (old_tab_strip_margins !=
          GetInsetsProperty(tab_strip_, views::kMarginsKey) ||
      old_scroll_button_margins !=
          GetInsetsProperty(tab_scroll_next_button_, views::kMarginsKey)) {
    GetLayoutManager()->InvalidateLayout();
  }
}

void BraveHorizontalTabStripRegionView::UpdateTrailingScrollButtonMargin(
    bool vertical_tabs) {
  if (!HaveScrollButtons()) {
    return;
  }

  if (vertical_tabs) {
    tab_scroll_next_button_->ClearProperty(views::kMarginsKey);
    return;
  }

  auto* strip = views::AsViewClass<BraveTabStrip>(tab_strip_.get());
  if (!strip) {
    tab_scroll_next_button_->ClearProperty(views::kMarginsKey);
    return;
  }

  BraveTabContainer* container = strip->GetBraveTabContainer();
  if (!container) {
    // Can be null if the container isn't yet created.
    tab_scroll_next_button_->ClearProperty(views::kMarginsKey);
    return;
  }

  const bool scroll_active = container->ShouldShowHorizontalScrollButton() &&
                             *show_horizontal_tab_scroll_buttons_;
  if (scroll_active) {
    // Upstream reserves a right margin on the tab strip so the layered NTB can
    // overlap it.  Move that reserve to the trailing scroll button: the strip
    // stays flush against the button, and Layout reads this margin to position
    // the NTB after the gap.
    int upstream_right = 0;
    if (auto* current = tab_strip_->GetProperty(views::kMarginsKey)) {
      upstream_right = current->right();
    }
    tab_scroll_next_button_->SetProperty(
        views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, upstream_right));
    // Clear the strip's right margin so tabs extend to the trailing button.
    if (auto* current = tab_strip_->GetProperty(views::kMarginsKey)) {
      tab_strip_->SetProperty(views::kMarginsKey,
                              gfx::Insets::TLBR(0, current->left(), 0, 0));
      tab_strip_->InvalidateLayout(/*avoid_propagate_during_layout=*/true);
    }
  } else {
    tab_scroll_next_button_->ClearProperty(views::kMarginsKey);
  }
}

void BraveHorizontalTabStripRegionView::OnDragEntered(
    const ui::DropTargetEvent& event) {
#if BUILDFLAG(IS_LINUX)
  if (!VerticalTabController::From(tab_strip_->GetBrowserWindowInterface())
           ->ShouldShowBraveVerticalTabs()) {
    return HorizontalTabStripRegionView::OnDragEntered(event);
  }

  // Upstream calls TabDragController::Drag() with event.root_location().
  // It should be screen cooridanated location but
  // |event|'s root_location() gives vertical tab widget coordinated location.
  return HorizontalTabStripRegionView::OnDragEntered(
      ConvertRootLocation(this, event));
#else
  return HorizontalTabStripRegionView::OnDragEntered(event);
#endif
}

int BraveHorizontalTabStripRegionView::OnDragUpdated(
    const ui::DropTargetEvent& event) {
#if BUILDFLAG(IS_LINUX)
  if (!VerticalTabController::From(tab_strip_->GetBrowserWindowInterface())
           ->ShouldShowBraveVerticalTabs()) {
    return HorizontalTabStripRegionView::OnDragUpdated(event);
  }

  // Upstream calls TabDragController::Drag() with event.root_location().
  // It should be screen cooridanated location but
  // |event|'s root_location() gives vertical tab widget coordinated location.
  return HorizontalTabStripRegionView::OnDragUpdated(
      ConvertRootLocation(this, event));
#else
  return HorizontalTabStripRegionView::OnDragUpdated(event);
#endif
}

void BraveHorizontalTabStripRegionView::Initialize() {
  // Use our own icon for the new tab button.
  if (auto* ntb = views::AsViewClass<TabStripControlButton>(new_tab_button_)) {
    ntb->SetVectorIcon(kLeoPlusAddIcon);
  }

  CreateWorkspaceButtonIfNeeded();
  CreateScrollButtonsIfNeeded();

  if (base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip)) {
    auto* bwi = tab_strip_->GetBrowserWindowInterface();
    CHECK(bwi);
    PrefService* prefs = bwi->GetProfile()->GetPrefs();
    CHECK(prefs);
    show_horizontal_tab_scroll_buttons_.Init(
        brave_tabs::kShowHorizontalTabScrollButtons, prefs,
        base::BindRepeating(&BraveHorizontalTabStripRegionView::
                                OnShowHorizontalTabScrollButtonsChanged,
                            base::Unretained(this)));
  }
}

BEGIN_METADATA(BraveHorizontalTabStripRegionView)
END_METADATA
