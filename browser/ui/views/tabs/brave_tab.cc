// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at http://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/views/tabs/brave_tab.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <utility>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "brave/browser/ui/color/brave_color_id.h"
#include "brave/browser/ui/containers/container_model.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/tabs/accent_color/brave_tab_accent_color_palette.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/grit/brave_generated_resources.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/alert/tab_alert_controller.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/views/tabs/hovercard/hover_card_anchor_target.h"
#include "chrome/browser/ui/views/tabs/tab/alert_indicator_button.h"
#include "chrome/browser/ui/views/tabs/tab/tab_close_button.h"
#include "chrome/browser/ui/views/tabs/tab/tab_icon.h"
#include "chrome/browser/ui/views/tabs/tab_slot_controller.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkBlendMode.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkPathMeasure.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/paint_recorder.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_palette.h"
#include "ui/gfx/favicon_size.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/paint_info.h"
#include "ui/views/view_class_properties.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/common/features.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "components/tabs/public/tab_interface.h"
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

namespace {

constexpr int kSmallAccentSize = 16;

// The duplicate highlight: a light that circles the tab outline at the same
// speed on horizontal and vertical tabs. It lasts two laps on horizontal tabs,
// and ends sooner on vertical tabs, fading out part way through the second.
constexpr base::TimeDelta kDuplicateHighlightLapDuration =
    base::Milliseconds(800);
constexpr base::TimeDelta kDuplicateHighlightHorizontalDuration =
    kDuplicateHighlightLapDuration * 2;
constexpr base::TimeDelta kDuplicateHighlightVerticalDuration =
    base::Seconds(1);
constexpr float kDuplicateHighlightThickness = 1.5f;
// Fraction of the outline covered by the light's fading tail.
constexpr float kDuplicateHighlightTailFraction = 0.35f;
constexpr int kDuplicateHighlightTailSegments = 16;
// Opacity of the glow inside the tab that follows the light, and the blur that
// softens it.
constexpr double kDuplicateHighlightFillOpacity = 0.2;
constexpr float kDuplicateHighlightFillBlur = 6.0f;
// How long the highlight takes to fade in and out, whatever its length, so it
// looks the same on horizontal and vertical tabs.
constexpr base::TimeDelta kDuplicateHighlightFadeInDuration =
    base::Milliseconds(80);
constexpr base::TimeDelta kDuplicateHighlightFadeOutDuration =
    base::Milliseconds(300);

#if BUILDFLAG(ENABLE_CONTAINERS)
std::optional<containers::ContainerModel> GetContainerModelForTab(
    const BraveTab& tab) {
  if (!tab.GetWidget()) {
    // Detached state.
    return std::nullopt;
  }

  if (!base::FeatureList::IsEnabled(containers::features::kContainers)) {
    return std::nullopt;
  }

  tabs::TabInterface* tab_interface = tab.tab_handle().Get();
  if (!tab_interface) {
    return std::nullopt;
  }

  content::WebContents* contents = tab_interface->GetContents();
  if (!contents) {
    return std::nullopt;
  }

  const std::string container_id =
      containers::GetContainerIdForWebContents(contents);
  if (container_id.empty()) {
    return std::nullopt;
  }

  Profile* profile = tab_interface->GetProfile();
  if (!profile) {
    return std::nullopt;
  }

  auto* service = ContainersServiceFactory::GetForProfile(profile);
  CHECK(service);

  auto container = service->GetRuntimeContainerById(container_id);
  CHECK(container);
  return containers::ContainerModel(
      std::move(container),
      tab.GetWidget()->GetCompositor()->device_scale_factor());
}

std::u16string GetContainerNameForTab(const BraveTab& tab) {
  auto container = GetContainerModelForTab(tab);
  if (!container) {
    return std::u16string();
  }

  if (!container->name().empty()) {
    return base::UTF8ToUTF16(container->name());
  }

  return base::UTF8ToUTF16(container->id());
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

}  // namespace

BraveTab::SmallAccentIconView::SmallAccentIconView() {
  SetCanProcessEventsWithinSubtree(false);
}

BraveTab::SmallAccentIconView::~SmallAccentIconView() = default;

void BraveTab::SmallAccentIconView::SetCanPaintToLayer(
    bool can_paint_to_layer) {
  if (can_paint_to_layer == can_paint_to_layer_) {
    return;
  }
  can_paint_to_layer_ = can_paint_to_layer;
  RefreshLayer();
}

void BraveTab::SmallAccentIconView::RefreshLayer() {
  if (can_paint_to_layer_ == !!layer()) {
    return;
  }

  if (can_paint_to_layer_) {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
  } else {
    DestroyLayer();
  }
}

void BraveTab::SmallAccentIconView::OnPaint(gfx::Canvas* canvas) {
  auto* tab = static_cast<BraveTab*>(parent());
  if (!tab->ShouldPaintTabAccent()) {
    // There could be a timing issue where small accent icon view isn't hidden
    // yet after a tab is being closed.
    return;
  }
  constexpr int kCenter = kSmallAccentSize / 2;

  if (auto accent_colors = tab->GetTabAccentColors();
      accent_colors.has_value()) {
    gfx::ScopedCanvas scoped_canvas(canvas);
    float scale = canvas->UndoDeviceScaleFactor();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(accent_colors->background_color);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    canvas->DrawCircle(gfx::PointF(kCenter * scale, kCenter * scale),
                       kCenter * scale, flags);

    flags.setColor(accent_colors->icon_border_color);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    canvas->DrawCircle(gfx::PointF(kCenter, kCenter), (kCenter - 0.5) * scale,
                       flags);
  }

  auto accent_icon = tab->GetTabAccentIcon();
  if (!accent_icon.IsEmpty()) {
    constexpr int kDestImageSize = 12;
    auto image = accent_icon.Rasterize(tab->GetColorProvider());
    canvas->DrawImageInt(image, 0, 0, image.width(), image.height(),
                         kCenter - kDestImageSize / 2,
                         kCenter - kDestImageSize / 2, kDestImageSize,
                         kDestImageSize, true);
  }
}

gfx::Size BraveTab::SmallAccentIconView::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(kSmallAccentSize, kSmallAccentSize);
}

BEGIN_METADATA(BraveTab, SmallAccentIconView)
END_METADATA

BraveTab::BraveTab(tabs::TabHandle handle, TabSlotController* controller)
    : Tab(handle, controller) {
  if (base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    InitTreeToggleButton();
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  small_accent_icon_view_ =
      AddChildView(std::make_unique<SmallAccentIconView>());
  small_accent_icon_view_->SetVisible(false);
  UpdateSmallAccentIconLayer();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
}

BraveTab::~BraveTab() = default;

void BraveTab::AddedToWidget() {
  Tab::AddedToWidget();
#if BUILDFLAG(ENABLE_CONTAINERS)
  UpdateSmallAccentIconLayer();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
}

void BraveTab::RemovedFromWidget() {
#if BUILDFLAG(ENABLE_CONTAINERS)
  StopObservingFullscreenChanges();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
  Tab::RemovedFromWidget();
}

bool BraveTab::IsHovering() const {
  // Upstream gives true when the tab is in split tab and another tab is
  // hovered. But, we only want to show hover effect for currently hovered tab.
  return mouse_hovered_;
}

void BraveTab::PaintChildren(const views::PaintInfo& info) {
  Tab::PaintChildren(info);

  if (!duplicate_shimmer_animation_.is_animating()) {
    return;
  }

  // Paint over the children so the outline isn't covered by them.
  ui::PaintRecorder recorder(info.context(), info.paint_recording_size(),
                             info.paint_recording_scale_x(),
                             info.paint_recording_scale_y(),
                             /*cache=*/nullptr);
  PaintDuplicateShimmer(recorder.canvas());
}

void BraveTab::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &duplicate_shimmer_animation_) {
    SchedulePaint();
    return;
  }
  Tab::AnimationEnded(animation);
}

void BraveTab::AnimationProgressed(const gfx::Animation* animation) {
  if (animation == &duplicate_shimmer_animation_) {
    SchedulePaint();
    return;
  }
  Tab::AnimationProgressed(animation);
}

void BraveTab::PlayDuplicateShimmer() {
  // A highlight that's already playing says the same thing; restarting it
  // would make the light jump back to the start.
  if (duplicate_shimmer_animation_.is_animating()) {
    return;
  }
  // Fixed for the whole animation so that it doesn't jump if the tab strip
  // orientation changes mid-way.
  duplicate_highlight_duration_ = GetDuplicateHighlightDuration();
  duplicate_shimmer_animation_.SetDuration(duplicate_highlight_duration_);
  duplicate_shimmer_animation_.Start();
}

base::TimeDelta BraveTab::GetDuplicateHighlightDuration() const {
  auto* vtc =
      VerticalTabController::From(controller()->GetBrowserWindowInterface());
  return vtc && vtc->ShouldShowBraveVerticalTabs()
             ? kDuplicateHighlightVerticalDuration
             : kDuplicateHighlightHorizontalDuration;
}

bool BraveTab::IsDuplicateShimmerPlaying() const {
  return duplicate_shimmer_animation_.is_animating();
}

void BraveTab::PaintDuplicateShimmer(gfx::Canvas* canvas) const {
  const ui::ColorProvider* color_provider = GetColorProvider();
  if (!color_provider) {
    return;
  }

  // Fades in quickly, then fades out while the light finishes circling.
  const double value = duplicate_shimmer_animation_.GetCurrentValue();
  const double duration_ms = duplicate_highlight_duration_.InMillisecondsF();
  const double envelope = std::clamp(
      std::min(value * duration_ms /
                   kDuplicateHighlightFadeInDuration.InMillisecondsF(),
               (1.0 - value) * duration_ms /
                   kDuplicateHighlightFadeOutDuration.InMillisecondsF()),
      0.0, 1.0);
  if (envelope <= 0) {
    return;
  }

  gfx::ScopedCanvas scoped_canvas(canvas);
  const float scale = canvas->UndoDeviceScaleFactor();
  const SkPath path =
      tab_style_views()->GetPath(TabStyle::PathType::kHighlight, scale, {});
  if (path.isEmpty()) {
    return;
  }

  // Clip to the tab shape and double the stroke width so the outline is drawn
  // only on the inside of the tab's edge.
  canvas->ClipPath(path, /*do_anti_alias=*/true);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(kDuplicateHighlightThickness * scale * 2);

  const SkColor color =
      color_provider->GetColor(kColorBraveTabDuplicateShimmer);
  auto with_opacity = [color](double opacity) {
    return SkColorSetA(color, static_cast<U8CPU>(SkColorGetA(color) * opacity));
  };

  const bool reduced_motion = gfx::Animation::PrefersReducedMotion();

  // With reduced motion, the whole tab is filled and outlined, and both simply
  // fade in and out.
  if (reduced_motion) {
    cc::PaintFlags fill_flags;
    fill_flags.setAntiAlias(true);
    fill_flags.setColor(
        with_opacity(envelope * kDuplicateHighlightFillOpacity));
    canvas->DrawPath(path, fill_flags);
    flags.setColor(with_opacity(envelope * 0.8));
    canvas->DrawPath(path, flags);
    return;
  }

  // A faint outline around the whole tab, so the tab reads as highlighted
  // while the light circles it.
  flags.setColor(with_opacity(envelope * 0.3));
  canvas->DrawPath(path, flags);

  SkPathMeasure measure(path, /*forceClosed=*/true);
  const float length = measure.getLength();
  if (length <= 0) {
    return;
  }

  // The head of the light travels around the outline at a constant speed,
  // followed by a tail that fades to nothing. The envelope softens its start
  // and end. Segments are ordered from the head to the end of the tail.
  const double laps =
      value * duration_ms / kDuplicateHighlightLapDuration.InMillisecondsF();
  const float head = length * static_cast<float>(laps - std::floor(laps));
  const float tail_length = length * kDuplicateHighlightTailFraction;

  std::array<SkPath, kDuplicateHighlightTailSegments> segments;
  for (int i = 0; i < kDuplicateHighlightTailSegments; ++i) {
    const float segment_end =
        head - tail_length * i / kDuplicateHighlightTailSegments;
    const float segment_start =
        head - tail_length * (i + 1) / kDuplicateHighlightTailSegments;

    // Normalize into [0, length), splitting the segment where it wraps past
    // the start of the outline.
    SkPathBuilder segment;
    auto add_segment = [&](float from, float to) {
      measure.getSegment(from, to, &segment, /*startWithMoveTo=*/true);
    };
    const float start =
        segment_start < 0 ? segment_start + length : segment_start;
    const float end = segment_end < 0 ? segment_end + length : segment_end;
    if (start <= end) {
      add_segment(start, end);
    } else {
      add_segment(start, length);
      add_segment(0, end);
    }
    segments[i] = segment.detach();
  }
  auto segment_opacity = [](int i) {
    return 1.0 - static_cast<double>(i) / kDuplicateHighlightTailSegments;
  };

  // The fill follows the light: each segment is stroked wide enough to reach
  // across the tab, within the clip to the tab shape. They're drawn from the
  // end of the tail to the head, replacing what's below, so where they overlap
  // the brighter one shows instead of them adding up. The result is blurred,
  // which smooths the steps between segments and softens the head's edge.
  {
    const SkRect bounds = path.getBounds();
    cc::PaintFlags fill_flags;
    fill_flags.setAntiAlias(true);
    fill_flags.setStyle(cc::PaintFlags::kStroke_Style);
    fill_flags.setStrokeWidth(std::min(bounds.width(), bounds.height()) * 2);
    fill_flags.setBlendMode(SkBlendMode::kSrc);

    cc::PaintFlags layer_flags;
    layer_flags.setAlphaf(
        static_cast<float>(envelope * kDuplicateHighlightFillOpacity));
    const float blur = kDuplicateHighlightFillBlur * scale;
    layer_flags.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        blur, blur, SkTileMode::kDecal, nullptr));
    canvas->SaveLayerWithFlags(layer_flags);
    for (int i = kDuplicateHighlightTailSegments - 1; i >= 0; --i) {
      fill_flags.setColor(with_opacity(segment_opacity(i)));
      canvas->DrawPath(segments[i], fill_flags);
    }
    canvas->Restore();
  }

  for (int i = 0; i < kDuplicateHighlightTailSegments; ++i) {
    flags.setColor(with_opacity(envelope * segment_opacity(i)));
    canvas->DrawPath(segments[i], flags);
  }
}

#if BUILDFLAG(ENABLE_CONTAINERS)
void BraveTab::MaybeStartObservingFullscreenChanges() {
  if (!small_accent_icon_view_ || fullscreen_subscription_) {
    return;
  }

  auto* browser = controller_->GetBrowserWindowInterface();
  if (!browser) {
    return;
  }

  auto* exclusive_access_manager = ExclusiveAccessManager::From(browser);
  if (!exclusive_access_manager) {
    return;
  }

  auto* fullscreen_controller =
      exclusive_access_manager->fullscreen_controller();
  if (!fullscreen_controller) {
    return;
  }

  // Observe changes to fullscreen state.
  fullscreen_subscription_ =
      ExclusiveAccessManager::From(browser)
          ->fullscreen_controller()
          ->RegisterOnFullscreenStateChanged(base::BindRepeating(
              &BraveTab::OnFullscreenStateChanged, base::Unretained(this)));
}
void BraveTab::StopObservingFullscreenChanges() {
  fullscreen_subscription_ = {};
}

void BraveTab::OnFullscreenStateChanged() {
  UpdateSmallAccentIconLayer();
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

void BraveTab::UpdateTabStyle() {
  ResetTabStyle(TabStyleViews::Create(CreateStyleDelegate(this),
                                      TabStripOrientation::kHorizontal));
  UpdateInsets();
  InvalidateLayout();
}

const tabs::TreeTabNode* BraveTab::GetTreeTabNode() const {
  if (tree_tab_node().has_value()) {
    return controller_->GetTreeTabNode(*tree_tab_node());
  }

  return nullptr;
}

int BraveTab::GetTreeHeight() const {
  if (tree_tab_node().has_value()) {
    return controller_->GetTreeHeight(*tree_tab_node());
  }

  return 0;
}

views::BubbleBorder::Arrow BraveTab::GetAnchorPosition() const {
  if (auto* vtc = VerticalTabController::From(
          controller()->GetBrowserWindowInterface());
      vtc && vtc->ShouldShowBraveVerticalTabs()) {
    return views::BubbleBorder::Arrow::LEFT_TOP;
  }

  return Tab::GetAnchorPosition();
}

std::u16string BraveTab::GetRenderedTooltipText(const gfx::Point& p) const {
  auto* browser = controller_->GetBrowserWindowInterface();
  if (browser &&
      brave_tabs::AreTooltipsEnabled(browser->GetProfile()->GetPrefs())) {
    std::u16string tooltip =
        Tab::GetTooltipText(data_.title, data_.alert_state);
#if BUILDFLAG(ENABLE_CONTAINERS)
    if (std::u16string container_name = GetContainerNameForTab(*this);
        !container_name.empty()) {
      tooltip = l10n_util::GetStringFUTF16(IDS_TOOLTIP_TAB_IN_CONTAINER,
                                           tooltip, container_name);
    }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
    return tooltip;
  }
  return TabSlotView::GetTooltipText();
}

int BraveTab::GetWidthOfLargestSelectableRegion() const {
  // Assume the entire region except the area that alert indicator/close buttons
  // occupied is available for click-to-select.
  // If neither are visible, the entire tab region is available.
  int selectable_width = width();
  if (alert_indicator_button_->GetVisible()) {
    selectable_width -= alert_indicator_button_->width();
  }

  if (close_button_->GetVisible()) {
    selectable_width -= close_button_->width();
  }

  if (tree_toggle_button_ && tree_toggle_button_->GetVisible()) {
    selectable_width -= tree_toggle_button_->width();
  }

  return std::max(0, selectable_width);
}

void BraveTab::ActiveStateChanged() {
  Tab::ActiveStateChanged();

  // This should be called whenever the active state changes
  // see comment on UpdateEnabledForMuteToggle();
  // https://github.com/brave/brave-browser/issues/23476/
  alert_indicator_button_->UpdateEnabledForMuteToggle();
}

std::optional<SkColor> BraveTab::GetGroupColor() const {
  // Hide tab border with group color as it doesn't go well with vertical tabs.
  if (auto* vtc = VerticalTabController::From(
          controller()->GetBrowserWindowInterface());
      vtc && vtc->ShouldShowBraveVerticalTabs()) {
    return {};
  }

  if (!tabs::HorizontalTabsUpdateEnabled()) {
    return Tab::GetGroupColor();
  }

  // Unlike upstream, tabs that are within a group are not given a border color.
  return {};
}

void BraveTab::UpdateIconVisibility() {
  Tab::UpdateIconVisibility();
  auto* vtc =
      VerticalTabController::From(controller()->GetBrowserWindowInterface());
  if (!vtc || !vtc->ShouldShowBraveVerticalTabs()) {
    return;
  }

  const auto is_at_min_width = IsAtMinWidthForVerticalTabStrip();
  if (data().pinned) {
    if (is_at_min_width) {
      // When pinned vertical tab is at min width, we show only icon.
      center_icon_ = true;
      showing_icon_ = !showing_alert_indicator_;
      showing_close_button_ = false;
      return;
    }

    // When we show only icon for pinned vertical tab, we want to keep it
    // centered all the time.
    if ((showing_icon_ || showing_alert_indicator_) &&
        !ShouldRenderAsNormalTab()) {
      center_icon_ = true;
    }

    // Don't optimize icon visibility when floating with completely hidden mode.
    // When floating from completely hidden, icon position could be changed
    // between centered and non-centered per tab width.
    // As it's shown from hidden and vice versa, it's hard to see
    // flickering, but flickering optimization is complicated, so just skip it.
    const bool is_floating = controller()->IsVerticalTabsFloating();
    if (is_floating && vtc->ShouldHideVerticalTabsCompletelyWhenCollapsed()) {
      return;
    }

    // To prevent flickering during the floating animation,
    // disable centering the icon.
    if (is_floating) {
      if (!showing_alert_indicator_) {
        showing_icon_ = true;
      }
      center_icon_ = false;
      showing_close_button_ = false;
      return;
    }

    // To prevent flickering during the collaps/expand animation,
    // put icon at center always.
    if (controller()->IsVerticalTabsAnimatingButNotFinalState()) {
      if (!showing_alert_indicator_) {
        showing_icon_ = true;
      }
      center_icon_ = true;
      showing_close_button_ = false;
      return;
    }

    return;
  }

  // To prevent flickering duing the toggle animation,
  // disable centering the icon.
  if (controller()->IsVerticalTabsAnimatingButNotFinalState()) {
    if (!showing_alert_indicator_) {
      showing_icon_ = true;
    }
    center_icon_ = false;
    showing_close_button_ = false;
    return;
  }

  if (is_at_min_width) {
    center_icon_ = true;

    const bool is_active = IsActive();
    const bool can_enter_floating_mode = vtc->IsFloatingVerticalTabsEnabled();
    const bool should_show_tree_toggle_button = CanShowTreeTabToggle();

    // When floating mode enabled, we don't show close button as the tab strip
    // will be expanded as soon as mouse hovers onto the tab.
    showing_close_button_ =
        !showing_alert_indicator_ && !can_enter_floating_mode && is_active;
    showing_icon_ = !showing_alert_indicator_ && !showing_close_button_ &&
                    !should_show_tree_toggle_button;
  }

  if (tree_toggle_button_ && HasTreeTabNodeDescendants() &&
      (showing_close_button_ || mouse_hovered_)) {
    // We show tree toggle button instead of close button when there are
    // descendants. We need to update the icon to show the correct collapsed
    // state, here. The toggle button's visibility is updated in Layout().
    UpdateTreeToggleButtonIcon();
  }
}

bool BraveTab::HasTreeTabNodeDescendants() const {
  if (auto* node = GetTreeTabNode()) {
    return node->height() > 0;
  }

  return false;
}

bool BraveTab::CanShowTreeTabToggle() const {
  if (!tree_toggle_button_ || !HasTreeTabNodeDescendants()) {
    return false;
  }

  // At minimum width, the toggle button covers the tab's entire clickable
  // area, so an inactive tab must remain selectable regardless of whether
  // its tree is collapsed or expanded (issue #58992).
  if (IsAtMinWidthForVerticalTabStrip() && !IsActive()) {
    return false;
  }

  return IsTreeNodeCollapsed() || mouse_hovered_;
}

void BraveTab::LayoutTreeToggleButton() {
  if (!tree_toggle_button_) {
    return;
  }

  auto* node = GetTreeTabNode();
  if (!node) {
    tree_toggle_button_->SetVisible(false);
    return;
  }

  const bool has_descendants = HasTreeTabNodeDescendants();
  const bool should_show_tree_toggle = CanShowTreeTabToggle();
  if (showing_close_button_ && has_descendants) {
    // In case of tree tab node has descendants, we show tree toggle button
    // instead of close button.
    tree_toggle_button_->SetBoundsRect(close_button_->bounds());
    close_button_->SetVisible(false);
    tree_toggle_button_->SetVisible(true);
  } else if (should_show_tree_toggle) {
    // Keep the inactive collapsed tab selectable when the vertical tab strip
    // is at its minimum width; the toggle would otherwise cover its click area.
    // Here, showing_close_button_ is false and the bounds of the close button
    // is incorrect, as upstream code skips close button when
    // showing_close_button_ is false. So we need to decide toggle button
    // bounds manually. This routine is simplified version of upstream code.
    // note that setting showing_close_button_ = true won't guarantee the
    // boolean value of showing_close_button_ to be true, as we wrapped it in
    // ControllableCloseButtonState, which considers the preference,
    // active/hovered state and etc.
    const gfx::Rect contents_rect = GetContentsBounds();
    int close_button_visible_size =
        GetLayoutConstant(LayoutConstant::kTabCloseButtonSize);
    const gfx::Size close_button_actual_size =
        close_button_->GetPreferredSize();
    const int x = std::max(
        contents_rect.right() - close_button_visible_size -
            (close_button_actual_size.width() - close_button_visible_size) / 2,
        contents_rect.CenterPoint().x() -
            (close_button_actual_size.width() / 2));
    const int y = contents_rect.CenterPoint().y() -
                  (close_button_actual_size.height() / 2);
    tree_toggle_button_->SetBoundsRect(
        gfx::Rect(x, y, close_button_actual_size.width(),
                  close_button_actual_size.height()));
    tree_toggle_button_->SetVisible(true);
  } else {
    // Otherwise, hide the button.
    tree_toggle_button_->SetVisible(false);
  }
}

void BraveTab::UpdateSmallAccentIconLayer() {
  if (!small_accent_icon_view_) {
    return;
  }
  const views::Widget* widget = GetWidget();

  // In order to be clipped by Tab::PaintChildren(), we need to set paint to
  // layer. Disable layer painting
  // * in fullscreen where the tab strip may be sliding in or out.
  // * when tab are scrollable(!CanPaintThrobberToLayer()), which needs to be
  //   clipped by viewport bound.
  small_accent_icon_view_->SetCanPaintToLayer(
      widget && !widget->IsFullscreen() &&
      controller_->CanPaintThrobberToLayer());
  small_accent_icon_view_->SchedulePaint();
}

void BraveTab::LayoutSmallTabAccentIcon() {
  if (!small_accent_icon_view_) {
    return;
  }

  const bool show_small_accent =
      ShouldPaintTabAccent() && !ShouldShowLargeAccentIcon();

#if BUILDFLAG(ENABLE_CONTAINERS)
  if (show_small_accent) {
    MaybeStartObservingFullscreenChanges();
  } else {
    StopObservingFullscreenChanges();
  }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  UpdateSmallAccentIconLayer();

  small_accent_icon_view_->SetVisible(show_small_accent);
  if (show_small_accent) {
    const auto tab_bounds = gfx::SkRectToRectF(
        tab_style_views()
            ->GetPath(TabStyle::PathType::kBorder, 1, /*flags=*/{})
            .getBounds());

    small_accent_icon_view_->SetBounds(
        std::min(tab_bounds.x(),
                 tab_bounds.CenterPoint().x() - kSmallAccentSize / 2),
        tab_bounds.bottom() - kSmallAccentSize + 1, kSmallAccentSize,
        kSmallAccentSize);
  }
}

#if BUILDFLAG(ENABLE_CONTAINERS)
void BraveTab::MaybeObserveContainerChanges() {
  if (!ShouldPaintTabAccent()) {
    containers_service_observation_.Reset();
    return;
  }

  auto* containers_service =
      ContainersServiceFactory::GetInstance()->GetForProfile(
          controller_->GetBrowserWindowInterface()->GetProfile());
  if (!containers_service) {
    containers_service_observation_.Reset();
    return;
  }

  if (containers_service_observation_.IsObservingSource(containers_service)) {
    return;
  }

  containers_service_observation_.Reset();
  containers_service_observation_.Observe(containers_service);
}

void BraveTab::OnContainersListChanged() {
  SchedulePaint();
  if (small_accent_icon_view_->layer()) {
    small_accent_icon_view_->SchedulePaint();
  }
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

bool BraveTab::IsTreeNodeCollapsed() const {
  if (auto* node = GetTreeTabNode()) {
    return node->collapsed();
  }

  return false;
}

void BraveTab::Layout(PassKey) {
  // Try update insets - this might not be the best place to update insets.
  // This is too frequent. Storage partition config was set to a contents
  // explicitly, we should migrate these to the the notification.
  if (GetInsets().left() != tab_style_views()->GetContentsInsets().left()) {
    UpdateInsets();
  }

  LayoutSuperclass<Tab>(this);

  CenterIconsInPinnedSplitTab();

  if (IsAtMinWidthForVerticalTabStrip()) {
    if (showing_close_button_) {
      close_button_->SetX(GetLocalBounds().CenterPoint().x() -
                          (close_button_->width() / 2));

      // In order to reset ink drop bounds based on new padding.
      auto* ink_drop = views::InkDrop::Get(close_button_)->GetInkDrop();
      DCHECK(ink_drop);
      ink_drop->HostSizeChanged(close_button_->size());
    }
  }

  LayoutTreeToggleButton();
  LayoutSmallTabAccentIcon();
}

void BraveTab::CenterIconsInPinnedSplitTab() {
  if (!data().pinned || !split().has_value() || ShouldRenderAsNormalTab()) {
    return;
  }

  auto* vtc =
      VerticalTabController::From(controller()->GetBrowserWindowInterface());
  if (!tabs::HorizontalTabsUpdateEnabled() &&
      (!vtc || !vtc->ShouldShowBraveVerticalTabs())) {
    return;
  }

  // Pinned tab icons are centered in the tab's bounds, but tabs in a split
  // view tile are painted with asymmetric insets. Move icons to the center of
  // the painted shape.
  const gfx::RectF shape_bounds = gfx::SkRectToRectF(
      tab_style_views()
          ->GetPath(TabStyle::PathType::kHighlight, 1, /*flags=*/{})
          .getBounds());
  if (shape_bounds.IsEmpty()) {
    return;
  }

  // The shape is in physical coordinates while child bounds are mirrored.
  const gfx::PointF shape_center = shape_bounds.CenterPoint();
  const gfx::Point center(
      GetMirroredXInView(base::ClampRound(shape_center.x())),
      base::ClampRound(shape_center.y()));
  for (views::View* view : std::initializer_list<views::View*>{
           icon_.get(), alert_indicator_button_.get()}) {
    if (view->GetVisible()) {
      view->SetPosition(gfx::Point(center.x() - view->width() / 2,
                                   center.y() - view->height() / 2));
    }
  }
}

void BraveTab::MaybeAdjustLeftForPinnedTab(gfx::Rect* bounds,
                                           int visual_width) const {
  if (auto* vtc = VerticalTabController::From(
          controller()->GetBrowserWindowInterface());
      !vtc || !vtc->ShouldShowBraveVerticalTabs()) {
    Tab::MaybeAdjustLeftForPinnedTab(bounds, visual_width);
    return;
  }

  // We keep favicon on fixed position so that it won't move left and right
  // during animation.
  bounds->set_x((tabs::kVerticalTabMinWidth - gfx::kFaviconSize) / 2);
  if (ShouldPaintTabAccent() && ShouldShowLargeAccentIcon()) {
    bounds->set_x(bounds->x() + kTabAccentIconAreaWidth);
  }
}

bool BraveTab::ShouldShowLargeAccentIcon() const {
  if (!ShouldPaintTabAccent()) {
    return false;
  }

  if (data().pinned) {
    return false;
  }

  if (controller()->ShouldAlwaysShowMiniTabAccent()) {
    return false;
  }

  if (auto* vtc = VerticalTabController::From(
          controller()->GetBrowserWindowInterface());
      vtc && vtc->ShouldShowBraveVerticalTabs()) {
    return width() >= tabs::kVerticalTabMinWidth + kTabAccentIconAreaWidth;
  }

  return width() >= tab_style()->GetStandardWidth(split().has_value()) * 0.5;
}

bool BraveTab::ShouldRenderAsNormalTab() const {
  if (IsAtMinWidthForVerticalTabStrip()) {
    // Returns false to hide title
    return false;
  }

  if (auto* vtc = VerticalTabController::From(
          controller()->GetBrowserWindowInterface());
      vtc && vtc->ShouldShowBraveVerticalTabs() && data().pinned &&
      !controller_->IsVerticalTabsFloating()) {
    // In cased of pinned vertical tabs, we never render as normal tab, i.e.
    // always show only icon.
    return false;
  }

  return Tab::ShouldRenderAsNormalTab();
}

bool BraveTab::IsAtMinWidthForVerticalTabStrip() const {
  auto* vtc =
      VerticalTabController::From(controller()->GetBrowserWindowInterface());
  return vtc && vtc->ShouldShowBraveVerticalTabs() &&
         width() <= tabs::kVerticalTabMinWidth;
}

void BraveTab::OnTabDataChanged(TabChangeType tab_change_type,
                                const tabs::TabData& tab_data) {
  const bool data_changed = tab_data != data_;
  Tab::OnTabDataChanged(tab_change_type, std::move(tab_data));

  // Our vertical tab uses CompoundTabContainer.
  // When tab is moved from the group by pinning, it's moved to
  // pinned TabContainer before its tab group id is cleared.
  // And it causes runtime crash as using this tab from pinned TabContainer
  // has assumption that it's not included in any group.
  // So, clear in-advance when tab enters to pinned TabContainer.
  auto* vtc =
      VerticalTabController::From(controller()->GetBrowserWindowInterface());
  if (data_changed && vtc && vtc->ShouldShowBraveVerticalTabs() &&
      data_.pinned) {
    SetGroup(std::nullopt);
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  MaybeObserveContainerChanges();
  UpdateSmallAccentIconLayer();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
}

bool BraveTab::IsActive() const {
  // When SideBySide is enabled, chromium gives true if tab is in split tab even
  // it's not active. We want to give true only for current active tab.
  return controller_->IsActiveTab(this);
}

TabSizeInfo BraveTab::GetTabSizeInfo() const {
  if (auto* vtc = VerticalTabController::From(
          controller()->GetBrowserWindowInterface());
      vtc && vtc->ShouldShowBraveVerticalTabs()) {
    return Tab::GetTabSizeInfo();
  }

  auto size_info = Tab::GetTabSizeInfo();
  const auto mode = controller()->GetTabMinWidthMode();
  size_info.min_active_width = GetTabMinWidthForMode(
      mode, size_info.min_active_width, size_info.standard_width);
  size_info.min_inactive_width = GetTabMinWidthForMode(
      mode, size_info.min_inactive_width, size_info.standard_width);

  if (controller()->IsHorizontalScrollingEnabled()) {
    // When horizontal scrollable tab strip is active (feature + pref), we
    // can have wider inactive tabs.
    const int min_active_width = tab_style()->GetMinimumActiveWidth(false);
    size_info.min_inactive_width =
        std::max(size_info.min_inactive_width, min_active_width);
  }

  return size_info;
}

TabNestingInfo BraveTab::GetTabNestingInfo() const {
  if (!tree_tab_node().has_value()) {
    return TabNestingInfo{};
  }

  if (!GetTreeTabNode()) {
    // The tab model in TabStripModel could be in detached state temporarily.
    return TabNestingInfo{};
  }

  return {.tree_height = GetTreeHeight(), .level = GetTreeTabNode()->level()};
}

void BraveTab::MaybeUpdateHoverStatus(const ui::MouseEvent& event) {
  Tab::MaybeUpdateHoverStatus(event);

  if (tree_tab_node().has_value()) {
    LayoutTreeToggleButton();
  }
}

bool BraveTab::IsInCollapsedTreeTabNode() const {
  if (!tree_tab_node().has_value()) {
    return false;
  }

  return controller_->IsInCollapsedTreeTabNode(*tree_tab_node());
}

bool BraveTab::ShouldPaintTabAccent() const {
  return controller_->ShouldPaintTabAccent(this);
}

std::optional<TabAccentColors> BraveTab::GetTabAccentColors() const {
  return controller_->GetTabAccentColors(this);
}

ui::ImageModel BraveTab::GetTabAccentIcon() const {
  return controller_->GetTabAccentIcon(this);
}

base::WeakPtr<BraveTab> BraveTab::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

#if BUILDFLAG(ENABLE_CONTAINERS)
std::optional<ContainerCardData> BraveTab::GetContainerCardData() const {
  if (!ShouldPaintTabAccent()) {
    return std::nullopt;
  }

  auto container = GetContainerModelForTab(*this);
  if (!container) {
    return std::nullopt;
  }

  const bool is_dark =
      GetWidget() &&
      GetWidget()->GetColorMode() == ui::ColorProviderKey::ColorMode::kDark;
  auto accent_color = accent_color::GetTabAccentColors(
      {
          .container_color = container->background_color(),
          .is_dark = is_dark,
          .is_pinned = false,
          .state = accent_color::TabAccentColorsParams::State::kActive,
      },
      GetColorProvider());

  return ContainerCardData{
      .container_name = base::UTF8ToUTF16(container->name()),
      .container_icon = container->icon(),
      .container_background_color = accent_color.background_color};
}
#endif

void BraveTab::InitTreeToggleButton() {
  constexpr int kButtonPadding = 12;
  const int icon_size = GetLayoutConstant(LayoutConstant::kTabCloseButtonSize);
  const int button_size = icon_size + kButtonPadding;
  auto tree_toggle = std::make_unique<views::ImageButton>(base::BindRepeating(
      &BraveTab::OnTreeToggleButtonPressed, base::Unretained(this)));
  tree_toggle->SetImageHorizontalAlignment(views::ImageButton::ALIGN_CENTER);
  tree_toggle->SetImageVerticalAlignment(views::ImageButton::ALIGN_MIDDLE);
  tree_toggle->SetPreferredSize(gfx::Size(button_size, button_size));
  tree_toggle->SetFocusBehavior(views::View::FocusBehavior::ACCESSIBLE_ONLY);
  tree_toggle->SetVisible(false);
  tree_toggle_button_ = AddChildView(std::move(tree_toggle));
}

void BraveTab::OnTreeToggleButtonPressed() {
  if (!tree_tab_node().has_value()) {
    return;
  }
  const tabs::TreeTabNode* node = GetTreeTabNode();
  if (!node) {
    return;
  }
  controller_->SetTreeTabNodeCollapsed(*tree_tab_node(), !node->collapsed());
}

void BraveTab::UpdateTreeToggleButtonIcon() {
  if (!tree_toggle_button_ || !GetTreeTabNode()) {
    return;
  }

  const int icon_size = GetLayoutConstant(LayoutConstant::kTabCloseButtonSize);
  const SkColor icon_color =
      tab_style_views()->CalculateTargetColors().foreground_color;
  const bool collapsed = GetTreeTabNode()->collapsed();
  const auto& icon = collapsed ? vector_icons::kSubmenuArrowChromeRefreshOldIcon
                               : vector_icons::kExpandMoreOldIcon;
  tree_toggle_button_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(icon, icon_color, icon_size));
  tree_toggle_button_->SetImageModel(
      views::Button::STATE_HOVERED,
      ui::ImageModel::FromVectorIcon(icon, icon_color, icon_size));
  tree_toggle_button_->SetImageModel(
      views::Button::STATE_PRESSED,
      ui::ImageModel::FromVectorIcon(icon, icon_color, icon_size));
}

// static
int BraveTab::GetTabMinWidthForMode(brave_tabs::TabMinWidthMode mode,
                                    int min_width,
                                    int standard_width) {
  switch (mode) {
    case brave_tabs::TabMinWidthMode::kDefault:
      return min_width;
    case brave_tabs::TabMinWidthMode::kMinimum:
      return min_width;
    case brave_tabs::TabMinWidthMode::kMedium:
      return 76;  // We're using this value from Firefox's default min width.
    case brave_tabs::TabMinWidthMode::kLarge:
      return standard_width / 2;
    case brave_tabs::TabMinWidthMode::kFull:
      return standard_width;
  }
}

BEGIN_METADATA(BraveTab)
END_METADATA
