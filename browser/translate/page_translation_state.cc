/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/translate/page_translation_state.h"

#include <optional>

#include "base/i18n/language_tag.h"
#include "base/i18n/tag_converters.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "components/translate/core/browser/language_state.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "url/origin.h"

namespace brave_translate {

namespace {

bool IsSameLanguage(const std::optional<base::i18n::LanguageTag>& pending,
                    std::string_view language) {
  const auto requested = base::i18n::GetLanguageTagFromString(language);
  return pending && requested &&
         pending->language_subtag() == requested->language_subtag();
}

}  // namespace

bool IsPageTranslationPending(content::RenderProcessHost* process_host,
                              const url::Origin& origin,
                              std::string_view source_language,
                              std::string_view target_language) {
  if (!process_host) {
    return false;
  }
  bool pending = false;
  process_host->ForEachRenderFrameHost([&](content::RenderFrameHost* frame) {
    if (pending || !frame->IsInPrimaryMainFrame() ||
        frame->GetLastCommittedOrigin() != origin) {
      return;
    }
    auto* web_contents = content::WebContents::FromRenderFrameHost(frame);
    auto* client = web_contents
                       ? ChromeTranslateClient::FromWebContents(web_contents)
                       : nullptr;
    if (!client) {
      return;
    }
    const translate::LanguageState& state = client->GetLanguageState();
    pending =
        state.translation_pending() &&
        IsSameLanguage(state.pending_source_language(), source_language) &&
        IsSameLanguage(state.pending_target_language(), target_language);
  });
  return pending;
}

}  // namespace brave_translate
