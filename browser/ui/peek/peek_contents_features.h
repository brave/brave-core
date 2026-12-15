/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_PEEK_PEEK_CONTENTS_FEATURES_H_
#define BRAVE_BROWSER_UI_PEEK_PEEK_CONTENTS_FEATURES_H_

namespace content {
class WebContents;
}  // namespace content

// A lightweight counterpart of `tabs::TabFeatures` for the contents shown in
// Peek, which is not a tab. Owned by `PeekContents`, which must keep
// `web_contents` alive for as long as this object exists.
class PeekContentsFeatures {
 public:
  explicit PeekContentsFeatures(content::WebContents& web_contents);
  PeekContentsFeatures(const PeekContentsFeatures&) = delete;
  PeekContentsFeatures& operator=(const PeekContentsFeatures&) = delete;
  ~PeekContentsFeatures();
};

#endif  // BRAVE_BROWSER_UI_PEEK_PEEK_CONTENTS_FEATURES_H_
