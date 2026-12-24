/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "ui/webui/webui_util.h"

#include <string>

#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "url/url_constants.h"

namespace webui {

namespace {

// A chrome-untrusted data source's name starts with chrome-untrusted://.
bool IsChromeUntrustedDataSource(content::WebUIDataSource* source) {
  static const base::NoDestructor<std::string> kChromeUntrustedSourceNamePrefix(
      base::StrCat(
          {content::kChromeUIUntrustedScheme, url::kStandardSchemeSeparator}));

  return source->GetSource().starts_with(*kChromeUntrustedSourceNamePrefix);
}

constexpr char kBraveUntrustedCSP[] =
    "script-src chrome-untrusted://resources "
    "'self';";

void MaybeOverrideBraveUntrustedCSP(content::WebUIDataSource* source) {
  if (IsChromeUntrustedDataSource(source)) {
    source->OverrideContentSecurityPolicy(
        network::mojom::CSPDirectiveName::ScriptSrc, kBraveUntrustedCSP);
  }
}

}  // namespace

}  // namespace webui

#include <ui/webui/webui_util.cc>
