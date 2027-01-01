/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/peek/peek_contents_features.h"

#include "brave/browser/brave_tab_helpers.h"
#include "chrome/browser/favicon/favicon_utils.h"
#include "chrome/browser/history/history_tab_helper.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_contents.h"

namespace {

// Tab features are only created for contents in a tab, but Peek needs these
// before then: the favicon is shown in the card and visits are recorded in
// history. Once the contents are in a tab, the tab features reuse them.
void AttachHelpersFromTabFeatures(content::WebContents& web_contents) {
  favicon::CreateContentFaviconDriverForWebContents(&web_contents);
  if (!Profile::FromBrowserContext(web_contents.GetBrowserContext())
           ->IsOffTheRecord()) {
    HistoryTabHelper::GetOrCreateForWebContents(&web_contents);
  }
}

}  // namespace

PeekContentsFeatures::PeekContentsFeatures(content::WebContents& web_contents) {
  // Peek isn't a tab, so the privacy-sensitive helpers must be attached here
  // for Shields and ephemeral storage to apply, before the page loads.
  brave::AttachPrivacySensitiveTabHelpers(&web_contents);
  AttachHelpersFromTabFeatures(web_contents);
}

PeekContentsFeatures::~PeekContentsFeatures() = default;
