/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/workspaces/workspace_row_view.h"

#include <string>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "brave/grit/brave_generated_resources.h"
#include "brave/ui/color/nala/nala_color_id.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_id.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"

namespace {

constexpr int kDeleteWorkspaceCommandId = 1;

std::u16string FormatStats(int tab_count) {
  return l10n_util::GetPluralStringFUTF16(IDS_WORKSPACE_ROW_STATS_TABS,
                                          tab_count);
}

}  // namespace

WorkspaceInfoButton::WorkspaceInfoButton(PressedCallback callback,
                                         std::string_view name,
                                         int tab_count)
    : Button(std::move(callback)) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      /*inside_border_insets=*/gfx::Insets::VH(4, 8),
      /*between_child_spacing=*/2));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStart);

  name_label_ =
      AddChildView(std::make_unique<views::Label>(base::UTF8ToUTF16(name)));
  const gfx::FontList& base_font = name_label_->font_list();
  name_label_->SetFontList(
      base_font.Derive(kTitleFontSize - base_font.GetFontSize(),
                       base_font.GetFontStyle(), gfx::Font::Weight::BOLD));
  name_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);

  stats_label_ =
      AddChildView(std::make_unique<views::Label>(FormatStats(tab_count)));
  stats_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
}

void WorkspaceInfoButton::SetSelected(bool selected) {
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  UpdateLabelColors();
}

void WorkspaceInfoButton::OnEnabledChanged() {
  Button::OnEnabledChanged();
  UpdateLabelColors();
}

void WorkspaceInfoButton::UpdateLabelColors() {
  // The selected background is a tint of the primary ramp rather than a solid
  // fill, so text on it has to be the matching interactive color -- white
  // would vanish against it in light mode.
  ui::ColorVariant color =
      !GetEnabled() ? ui::ColorVariant(nala::kColorTextDisabled)
      : selected_   ? ui::ColorVariant(nala::kColorTextInteractive)
                    : ui::ColorVariant(ui::kColorLabelForeground);
  name_label_->SetEnabledColor(color);
  stats_label_->SetEnabledColor(color);
}

BEGIN_METADATA(WorkspaceInfoButton)
END_METADATA

WorkspaceRowView::WorkspaceRowView(std::string_view name,
                                   int tab_count,
                                   RowClickedCallback on_workspace_selected,
                                   RowClickedCallback on_delete_clicked)
    : on_delete_(std::move(on_delete_clicked)) {
  SetNotifyEnterExitOnChild(true);

  auto* row_layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 0));

  row_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  info_button_ = AddChildView(std::make_unique<WorkspaceInfoButton>(
      std::move(on_workspace_selected), name, tab_count));
  row_layout->SetFlexForView(info_button_, 1);

  if (!on_delete_) {
    return;
  }

  auto more_btn = views::CreateVectorImageButtonWithNativeTheme(
      base::BindRepeating(&WorkspaceRowView::ShowMoreMenu,
                          base::Unretained(this)),
      kLeoMoreVerticalIcon);
  more_btn->SetPreferredSize(gfx::Size(27, 27));
  more_btn->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_WORKSPACE_ROW_MORE_BUTTON_TOOLTIP));
  more_btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 5));
  more_button_ = AddChildView(std::move(more_btn));
}

WorkspaceRowView::~WorkspaceRowView() = default;

void WorkspaceRowView::SetSelected(bool selected) {
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  UpdateBackground();
  UpdateChildSelectionStyling();
}

void WorkspaceRowView::SetAvailable(bool available) {
  if (available_ == available) {
    return;
  }
  available_ = available;
  info_button_->SetEnabled(available);
  if (more_button_) {
    // The menu acts on the row, so it goes quiet along with the row itself.
    more_button_->SetEnabled(available);
  }
  info_button_->SetTooltipText(
      available ? std::u16string()
                : l10n_util::GetStringUTF16(
                      IDS_WORKSPACE_ROW_OPEN_IN_ANOTHER_WINDOW_TOOLTIP));
  UpdateBackground();
}

void WorkspaceRowView::OnMouseEntered(const ui::MouseEvent& event) {
  views::View::OnMouseEntered(event);
  UpdateBackground();
}

void WorkspaceRowView::OnMouseExited(const ui::MouseEvent& event) {
  views::View::OnMouseExited(event);
  UpdateBackground();
}

void WorkspaceRowView::UpdateBackground() {
  // An unavailable row cannot be picked, so it should not look like it can.
  const bool hovered = available_ && View::IsMouseHovered();
  if (selected_) {
    // Step along the primary ramp on hover so the active row still responds to
    // the pointer: lighter in dark mode, deeper in light mode.
    SetBackground(views::CreateSolidBackground(
        hovered ? nala::kColorPrimary20 : nala::kColorContainerInteractive));
  } else if (hovered) {
    SetBackground(views::CreateSolidBackground(
        nala::kColorDesktopbrowserMenuBackgroundHover));
  } else {
    SetBackground(nullptr);
  }
}

void WorkspaceRowView::UpdateChildSelectionStyling() {
  info_button_->SetSelected(selected_);

  if (!more_button_) {
    return;
  }

  views::SetImageFromVectorIconWithColor(
      more_button_, kLeoMoreVerticalIcon,
      selected_ ? views::IconColors(nala::kColorIconInteractive,
                                    ui::kColorIconDisabled)
                : views::IconColors(ui::kColorIcon, ui::kColorIconDisabled));
}

void WorkspaceRowView::ShowMoreMenu() {
  menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  menu_model_->AddItemWithStringId(kDeleteWorkspaceCommandId,
                                   IDS_WORKSPACE_ROW_MENU_DELETE_WORKSPACE);
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_model_.get(), views::MenuRunner::HAS_MNEMONICS);
  menu_runner_->RunMenuAt(GetWidget(), /*button_controller=*/nullptr,
                          more_button_->GetBoundsInScreen(),
                          views::MenuAnchorPosition::kTopRight,
                          ui::mojom::MenuSourceType::kMouse);
}

void WorkspaceRowView::ExecuteCommand(int command_id, int event_flags) {
  if (command_id == kDeleteWorkspaceCommandId) {
    on_delete_.Run();
  }
}

void WorkspaceRowView::MenuClosed(ui::SimpleMenuModel* source) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, menu_model_.release());
}

BEGIN_METADATA(WorkspaceRowView)
END_METADATA
