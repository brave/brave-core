/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/views/controls/rich_hover_button.h"
#include "ui/views/view.h"

namespace {

void HideCookiesUI(views::View* cookies_description_wrapper,
                   views::View* third_party_cookies_container,
                   views::View* cookies_buttons_container_view,
                   raw_ptr<RichHoverButton>& cookies_dialog_button) {
  // Hide cookies description and link to settings.
  cookies_description_wrapper->SetVisible(false);
  third_party_cookies_container->SetVisible(false);

  // Remove separator.
  // cookies_buttons_container_view_'s children are:
  // [0]: separator
  // [1]: on-site data button row, which we want to keep
  if (cookies_buttons_container_view &&
      cookies_buttons_container_view->children().size() > 0) {
    // Setting `cookies_dialog_button_` to nullptr as removing the first child
    // view below will result in this pointer being invalidated.
    cookies_dialog_button = nullptr;

    cookies_buttons_container_view->RemoveChildViewT(
        cookies_buttons_container_view->children()[0]);
  }
}

}  // namespace

#include <chrome/browser/ui/views/page_info/page_info_cookies_content_view.cc>
