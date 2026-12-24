/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "base/strings/strcat.h"
#include "base/values.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace {

void BraveClearShieldsMetadata(HostContentSettingsMap* settings_map,
                               const GURL& url) {
  if (!url.is_valid()) {
    return;
  }
  settings_map->SetWebsiteSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_SHIELDS_METADATA, base::Value());

  // Clear both http and https on Android. For some reason, Android may pass
  // http origin into this function even if the site is using https.
  const bool is_http = url.SchemeIs(url::kHttpScheme);
  const GURL additional_url(
      base::StrCat({is_http ? url::kHttpsScheme : url::kHttpScheme,
                    url::kStandardSchemeSeparator, url.host()}));
  settings_map->SetWebsiteSettingDefaultScope(
      additional_url, additional_url,
      ContentSettingsType::BRAVE_SHIELDS_METADATA, base::Value());
}

}  // namespace

#include <components/browser_ui/site_settings/android/website_preference_bridge.cc>
