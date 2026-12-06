/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACES_BUBBLE_CONTROLLER_H_
#define BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACES_BUBBLE_CONTROLLER_H_

#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"

class BrowserWindowInterface;
class WorkspaceDialog;
class WorkspacesBubbleView;

namespace views {
class View;
}  // namespace views

// Owns the workspaces bubble and the "new space" dialog. Both use the
// CLIENT_OWNS_WIDGET ownership model, and because their delegates are not also
// Views, the Widget does not delete them. The controller therefore owns both
// the delegate and its Widget, and tears them down (Widget first, then
// delegate, since the delegate must outlive the Widget) when the widget closes.
// The controller instance lives in the browser window features and gets called
// by the tab strip region view that hosts the workspaces button.
class WorkspacesBubbleController {
 public:
  DECLARE_USER_DATA(WorkspacesBubbleController);

  // `host` is the UnownedUserDataHost of the browser window this controller
  // belongs to.
  explicit WorkspacesBubbleController(ui::UnownedUserDataHost& host);
  ~WorkspacesBubbleController();

  WorkspacesBubbleController(const WorkspacesBubbleController&) = delete;
  WorkspacesBubbleController& operator=(const WorkspacesBubbleController&) =
      delete;

  // Returns the instance owned by `browser`, or nullptr.
  static WorkspacesBubbleController* From(BrowserWindowInterface* browser);

  // Shows the workspaces bubble anchored to |anchor_view|. |browser| is the
  // window the bubble acts on: workspaces load into it and save from it. Does
  // nothing if the bubble is already showing.
  void ShowBubble(views::View* anchor_view, BrowserWindowInterface* browser);

 private:
  // Shows the modal workspace dialog, creating a space when
  // |workspace_to_rename| is empty and renaming that one when it is set.
  // Invoked by the bubble's New Space and Settings actions; uses the browser
  // and parent window captured by ShowBubble().
  void ShowWorkspaceDialog(std::optional<base::Uuid> workspace_to_rename);

  // Close handlers for the two widgets. With CLIENT_OWNS_WIDGET the close path
  // is routed here synchronously and we are responsible for destroying the
  // Widget and its delegate. Destruction is deferred because the delegate
  // (e.g. a button handler that called Widget::Close()) may still be on the
  // stack when this runs.
  //
  // Ownership stays with this controller across that hop. Handing it to
  // DeleteSoon() instead would let a delegate outlive the controller, and so
  // outlive the browser window that its raw_ptr points at.
  void OnBubbleClosed(views::Widget::ClosedReason reason);
  void OnWorkspaceDialogClosed(views::Widget::ClosedReason reason);

  // Widget first, then the delegate it was pointing at.
  void DestroyBubble();
  void DestroyWorkspaceDialog();

  // Captured when the bubble is shown and used to launch the workspace
  // dialog.
  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  gfx::NativeWindow parent_window_ = gfx::NativeWindow();

  // Each delegate is declared before its Widget so that, if the controller is
  // destroyed while a widget is open, the Widget is destroyed first (members
  // are destroyed in reverse declaration order).
  std::unique_ptr<WorkspacesBubbleView> bubble_;
  std::unique_ptr<views::Widget> bubble_widget_;
  std::unique_ptr<WorkspaceDialog> workspace_dialog_;
  std::unique_ptr<views::Widget> workspace_dialog_widget_;

  ui::ScopedUnownedUserData<WorkspacesBubbleController>
      scoped_unowned_user_data_;

  base::WeakPtrFactory<WorkspacesBubbleController> weak_factory_{this};
};

#endif  // BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACES_BUBBLE_CONTROLLER_H_
