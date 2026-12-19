// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_BRAVE_HELP_BUBBLE_BRAVE_HELP_BUBBLE_DELEGATE_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_BRAVE_HELP_BUBBLE_BRAVE_HELP_BUBBLE_DELEGATE_VIEW_H_

#include <memory>
#include <string>

#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/font.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/label.h"

class BraveHelpBubbleDelegateView : public views::BubbleDialogDelegateView {
  METADATA_HEADER(BraveHelpBubbleDelegateView, views::BubbleDialogDelegateView)
 public:

  explicit BraveHelpBubbleDelegateView(View* anchor_view,
                                       const std::string& text);
  BraveHelpBubbleDelegateView(const BraveHelpBubbleDelegateView&) = delete;
  BraveHelpBubbleDelegateView& operator=(const BraveHelpBubbleDelegateView&) =
      delete;
  ~BraveHelpBubbleDelegateView() override;

 private:
  // views::BubbleDialogDelegate
  std::unique_ptr<views::FrameView> CreateFrameView(
      views::Widget* widget) override;

  void SetUpLabel(views::Label* label,
                  const std::u16string& text,
                  int font_size,
                  gfx::Font::Weight font_weight);
};

#endif  // BRAVE_BROWSER_UI_VIEWS_BRAVE_HELP_BUBBLE_BRAVE_HELP_BUBBLE_DELEGATE_VIEW_H_
