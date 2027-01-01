/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_TRANSLATE_PAGE_TRANSLATION_STATE_H_
#define BRAVE_BROWSER_TRANSLATE_PAGE_TRANSLATION_STATE_H_

#include <string_view>

namespace content {
class RenderProcessHost;
}  // namespace content

namespace url {
class Origin;
}  // namespace url

namespace brave_translate {

// Whether the user's translation of a page of `origin` in `process_host` is
// in progress, from `source_language` to `target_language` (compared by
// language, not region). Brave's page translation reads the on-device
// availability of exactly this pair, which Chromium masks for languages
// outside the accept languages: the user asked for it.
bool IsPageTranslationPending(content::RenderProcessHost* process_host,
                              const url::Origin& origin,
                              std::string_view source_language,
                              std::string_view target_language);

}  // namespace brave_translate

#endif  // BRAVE_BROWSER_TRANSLATE_PAGE_TRANSLATION_STATE_H_
