/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACE_ROW_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACE_ROW_VIEW_H_

#include <memory>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"

namespace views {
class Label;
class ImageButton;
class MenuRunner;
}  // namespace views

// Absolute size, in pixels, for the workspace title text. Using an absolute
// size rather than a delta keeps the title consistent regardless of the
// platform's default UI font size.
inline constexpr int kTitleFontSize = 14;

// Clickable two-row view: bold workspace name on top, stats below.
class WorkspaceInfoButton : public views::Button {
  METADATA_HEADER(WorkspaceInfoButton, views::Button)
 public:
  WorkspaceInfoButton(PressedCallback callback,
                      std::string_view name,
                      int tab_count);

  void SetSelected(bool selected);

  // views::Button:
  void OnEnabledChanged() override;

 private:
  void UpdateLabelColors();

  bool selected_ = false;
  raw_ptr<views::Label> name_label_;
  raw_ptr<views::Label> stats_label_;
};

// A workspace list row that highlights its background on hover and shows a
// darker tint when selected.  SetNotifyEnterExitOnChild propagates mouse
// enter/exit from child buttons up to this view so the whole row responds.
//
// Passing a null |on_delete_clicked| omits the overflow menu, which is how the
// window's unmanaged row is rendered: it is implicit and cannot be deleted.
//
// A row can also be marked unavailable, which is how a workspace already open
// in another window is shown: it stays listed, but cannot be picked until the
// window holding it lets go.
class WorkspaceRowView : public views::View,
                         public ui::SimpleMenuModel::Delegate {
  using RowClickedCallback = base::RepeatingCallback<void()>;

  METADATA_HEADER(WorkspaceRowView, views::View)
 public:
  WorkspaceRowView(std::string_view name,
                   int tab_count,
                   RowClickedCallback on_workspace_selected,
                   RowClickedCallback on_delete_clicked);
  ~WorkspaceRowView() override;

  void SetSelected(bool selected);

  // Marks the row as pickable or not. An unavailable row does not respond to
  // clicks or hover.
  void SetAvailable(bool available);

  // views::View:
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;
  void MenuClosed(ui::SimpleMenuModel* source) override;

 private:
  void UpdateBackground();
  void UpdateChildSelectionStyling();
  void ShowMoreMenu();

  bool selected_ = false;
  bool available_ = true;

  RowClickedCallback on_delete_;
  std::unique_ptr<ui::SimpleMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  raw_ptr<WorkspaceInfoButton> info_button_;
  raw_ptr<views::ImageButton> more_button_ = nullptr;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACE_ROW_VIEW_H_
