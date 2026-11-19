/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/peek/buildflags/buildflags.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_PEEK)
#include "base/feature_list.h"
#include "brave/components/peek/common/features.h"
#endif

namespace content {

// While Peek is enabled, Alt+click on an http(s) link goes to the browser as a
// save-to-disk open instead of starting the download in the renderer, so that
// the browser can open the link in Peek. Peek is desktop-only.
bool ShouldOpenDownloadInPeek(const GURL& url) {
#if BUILDFLAG(ENABLE_PEEK)
  return base::FeatureList::IsEnabled(peek::features::kBravePeek) &&
         url.SchemeIsHTTPOrHTTPS();
#else
  return false;
#endif
}

}  // namespace content
