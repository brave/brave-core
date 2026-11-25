/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_CONTENT_HASH_CHECKER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_CONTENT_HASH_CHECKER_H_

#include <cstdint>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_shields/core/browser/content_hash_list.h"
#include "brave/components/brave_shields/core/common/content_hash_checker.mojom-shared.h"
#include "brave/content/public/browser/devtools/adblock_devtools_instumentation.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {

class AdBlockService;

// What the hashed body is. Selects the action for a listed copy that no
// $redirect rule replaces.
enum class ContentHashResourceKind {
  // Blocked.
  kScript,
  // Replaced with a no-op, which also neutralizes an installed worker on its
  // next update (a blocked update would leave it running).
  kServiceWorker,
  // Dedicated or shared worker. Blocked.
  kWorker,
};

// Content-aware resource blocking (CARB) decision. For a body whose hash is on
// the ContentHashList, re-checks its URL with the path replaced by the list's
// canonical path, treating it as already matched (the spec's `did_match`):
// it's acted on unless an exception applies to the canonical or original URL,
// and replaced if a $redirect rule covers the canonical URL. First-party copies
// are treated the same as third-party ones. Inputs must be trusted. UI thread
// only.
class ContentHashChecker {
 public:
  struct Request {
    Request();
    Request(const Request&);
    Request& operator=(const Request&);
    ~Request();

    GURL url;
    ContentHashList::Hash sha256{};
    uint64_t size = 0;
    // Shields gating follows the top-level site.
    GURL top_frame_url;
    // For rule options such as $domain and $third-party.
    url::Origin initiator;
    ContentHashResourceKind kind = ContentHashResourceKind::kScript;
    bool want_devtools_info = false;
  };

  struct Result {
    Result();
    Result(Result&&);
    Result& operator=(Result&&);
    ~Result();

    mojom::ContentHashAction action = mojom::ContentHashAction::kAllow;
    // Set for kReplace.
    std::string replacement;
    // Empty if the engine wasn't consulted.
    GURL canonical_url;
    std::optional<content::devtools_instrumentation::AdblockInfo> devtools_info;
  };

  using Callback = base::OnceCallback<void(Result)>;

  ContentHashChecker(
      AdBlockService* ad_block_service,
      const ContentHashList* list,
      scoped_refptr<HostContentSettingsMap> settings_map,
      scoped_refptr<content_settings::CookieSettings> cookie_settings);
  ContentHashChecker(const ContentHashChecker&) = delete;
  ContentHashChecker& operator=(const ContentHashChecker&) = delete;
  ~ContentHashChecker();

  // `callback` may run synchronously, and doesn't run if `this` is destroyed
  // first.
  void Check(const Request& request, Callback callback);

 private:
  const raw_ptr<AdBlockService> ad_block_service_;
  const raw_ptr<const ContentHashList> list_;
  const scoped_refptr<HostContentSettingsMap> settings_map_;
  const scoped_refptr<content_settings::CookieSettings> cookie_settings_;
  base::WeakPtrFactory<ContentHashChecker> weak_factory_{this};
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_CONTENT_HASH_CHECKER_H_
