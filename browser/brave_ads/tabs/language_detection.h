/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_ADS_TABS_LANGUAGE_DETECTION_H_
#define BRAVE_BROWSER_BRAVE_ADS_TABS_LANGUAGE_DETECTION_H_

#include <optional>
#include <string>

namespace content {
class WebContents;
}  // namespace content

namespace brave_ads {

// Returns the page's source language as detected by Translate, or
// `std::nullopt` if Translate found none.
std::optional<std::string> DetectedLanguage(content::WebContents& web_contents);

}  // namespace brave_ads

#endif  // BRAVE_BROWSER_BRAVE_ADS_TABS_LANGUAGE_DETECTION_H_
