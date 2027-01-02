// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/untrusted_favicon_source.h"

#include <string>

#include "base/strings/strcat.h"
#include "brave/components/constants/webui_url_constants.h"
#include "components/favicon_base/favicon_url_parser.h"

UntrustedFaviconSource::UntrustedFaviconSource(Profile* profile)
    : FaviconSource(profile, chrome::FaviconUrlFormat::kFavicon2) {}

UntrustedFaviconSource::~UntrustedFaviconSource() = default;

std::string UntrustedFaviconSource::GetSource() {
  return kUntrustedFavicon2URL;
}

std::string UntrustedFaviconSource::GetAccessControlAllowOriginForOrigin(
    const std::string& origin) {
  // Every chrome-untrusted:// page is cross-origin to this source, so each one
  // that loads images from it must be allowed explicitly.
  if (base::StrCat({origin, "/"}) == kAIChatUntrustedConversationUIURL) {
    return origin;
  }
  return FaviconSource::GetAccessControlAllowOriginForOrigin(origin);
}
