/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/tabs/language_detection.h"

#include "chrome/browser/translate/chrome_translate_client.h"
#include "components/translate/core/browser/language_state.h"
#include "content/public/browser/web_contents.h"

namespace brave_ads {

std::optional<std::string> DetectedLanguage(
    content::WebContents& web_contents) {
  ChromeTranslateClient* const translate_client =
      ChromeTranslateClient::FromWebContents(&web_contents);
  if (!translate_client) {
    return std::nullopt;
  }

  const std::string& source_language =
      translate_client->GetLanguageState().source_language();
  if (source_language.empty()) {
    return std::nullopt;
  }

  return source_language;
}

}  // namespace brave_ads
