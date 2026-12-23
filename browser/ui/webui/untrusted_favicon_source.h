// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_UNTRUSTED_FAVICON_SOURCE_H_
#define BRAVE_BROWSER_UI_WEBUI_UNTRUSTED_FAVICON_SOURCE_H_

#include <string>

#include "chrome/browser/ui/webui/favicon_source.h"

class Profile;

// Serves chrome-untrusted://favicon2, so that chrome-untrusted:// WebUIs can
// show the favicons which the browser has stored. Upstream no longer has an
// untrusted variant of FaviconSource.
class UntrustedFaviconSource : public FaviconSource {
 public:
  explicit UntrustedFaviconSource(Profile* profile);
  UntrustedFaviconSource(const UntrustedFaviconSource&) = delete;
  UntrustedFaviconSource& operator=(const UntrustedFaviconSource&) = delete;
  ~UntrustedFaviconSource() override;

  // FaviconSource:
  std::string GetSource() override;
  std::string GetAccessControlAllowOriginForOrigin(
      const std::string& origin) override;
};

#endif  // BRAVE_BROWSER_UI_WEBUI_UNTRUSTED_FAVICON_SOURCE_H_
