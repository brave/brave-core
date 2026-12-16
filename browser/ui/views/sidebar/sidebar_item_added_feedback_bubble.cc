/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/sidebar/sidebar_item_added_feedback_bubble.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "brave/app/vector_icons/vector_icons.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/grit/brave_generated_resources.h"
#include "brave/ui/color/nala/nala_color_id.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "components/prefs/pref_service.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_frame_view.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"

namespace {
constexpr int kFadeoutDurationInMs = 500;
}  // namespace

// static
views::Widget* SidebarItemAddedFeedbackBubble::Create(
    views::View* anchor_view,
    views::View* items_contents_view,
    PrefService* prefs) {
  auto* delegate = new SidebarItemAddedFeedbackBubble(
      anchor_view, items_contents_view, prefs);
  auto* bubble = views::BubbleDialogDelegateView::CreateBubble(delegate);
  auto* frame_view = delegate->GetBubbleFrameView();
  frame_view->SetContentMargins(gfx::Insets::VH(10, 18));
  frame_view->SetDisplayVisibleArrow(true);
  delegate->SizeToContents();
  frame_view->SetRoundedCorners(
      gfx::RoundedCornersF(ChromeLayoutProvider::Get()->GetCornerRadiusMetric(
          views::ShapeContextTokens::kDialogRadius)));

  return bubble;
}

SidebarItemAddedFeedbackBubble::SidebarItemAddedFeedbackBubble(
    views::View* anchor_view,
    views::View* items_contents_view,
    PrefService* prefs)
    : BubbleDialogDelegateView(anchor_view,
                               sidebar::GetBubbleArrowForSidebar(prefs)),
      animation_(base::Milliseconds(kFadeoutDurationInMs), 60, this) {
  set_shadow_config({
      .shadow_type = views::BubbleBorder::STANDARD_SHADOW,
      .elevation = ChromeLayoutProvider::Get()->GetShadowElevationMetric(
          views::Emphasis::kHigh),
  });
  // This bubble uses same color for all themes.
  SetBackgroundColor(nala::kColorPrimitiveBrandsPrimaryFixed);
  set_margins(gfx::Insets());
  set_frame_margins({.title = gfx::Insets()});
  SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));

  AddChildViews();
  observed_.Observe(items_contents_view);
}

SidebarItemAddedFeedbackBubble::~SidebarItemAddedFeedbackBubble() = default;

void SidebarItemAddedFeedbackBubble::OnWidgetVisibilityChanged(
    views::Widget* widget,
    bool visible) {
  BubbleDialogDelegateView::OnWidgetVisibilityChanged(widget, visible);
  if (visible && !fade_timer_.IsRunning()) {
    constexpr int kFadeoutStartTimeInMs = 2500;
    fade_timer_.Start(
        FROM_HERE, base::Milliseconds(kFadeoutStartTimeInMs),
        base::BindOnce(&gfx::Animation::Start, base::Unretained(&animation_)));
  }
}

void SidebarItemAddedFeedbackBubble::OnWidgetDestroying(views::Widget* widget) {
  fade_timer_.Stop();
  animation_.Stop();
}

void SidebarItemAddedFeedbackBubble::AnimationProgressed(
    const gfx::Animation* animation) {
  GetWidget()->GetLayer()->SetOpacity(animation->CurrentValueBetween(1.0, 0.0));
}

void SidebarItemAddedFeedbackBubble::AnimationEnded(
    const gfx::Animation* animation) {
  AnimationProgressed(animation);
  GetWidget()->Close();
}

void SidebarItemAddedFeedbackBubble::OnViewBoundsChanged(View* observed_view) {
  // Re-position as SidebarItemsContentsView's bounds changed. This change also
  // causes' anchor's position from widget point of view.
  SizeToContents();
}

void SidebarItemAddedFeedbackBubble::OnViewIsDeleting(View* observed_view) {
  // The observed SidebarItemsContentsView is going away (e.g. on browser
  // shutdown, before this bubble's widget is destroyed). Stop observing so the
  // ScopedObservation is not torn down against freed memory.
  observed_.Reset();
}

void SidebarItemAddedFeedbackBubble::AddChildViews() {
  auto* layout_manager = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical));
  layout_manager->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStart);

  auto* first_row = AddChildView(std::make_unique<views::View>());
  constexpr int kChildSpacing = 6;
  first_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      kChildSpacing));
  auto* image = first_row->AddChildView(std::make_unique<views::ImageView>());
  image->SetImage(ui::ImageModel::FromVectorIcon(kSidebarItemAddedCheckIcon,
                                                 nala::kColorWhite));
  // Use 12pt and 600 weight.
  auto* label = first_row->AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_SIDEBAR_ADDED_FEEDBACK_TITLE_1),
      views::Label::CustomFont(
          {views::Label::GetDefaultFontList().DeriveWithWeight(
              gfx::Font::Weight::SEMIBOLD)})));
  label->SetAutoColorReadabilityEnabled(false);
  label->SetEnabledColor(nala::kColorWhite);

  // 11pt (1 decreased from default(12)) and 500 weight.
  label = AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_SIDEBAR_ADDED_FEEDBACK_TITLE_2),
      views::Label::CustomFont(
          {views::Label::GetDefaultFontList()
               .DeriveWithSizeDelta(-1)
               .DeriveWithWeight(gfx::Font::Weight::MEDIUM)})));
  label->SetAutoColorReadabilityEnabled(false);
  label->SetEnabledColor(nala::kColorWhite);
}

BEGIN_METADATA(SidebarItemAddedFeedbackBubble)
END_METADATA
