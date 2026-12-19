// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_URL_FILTERING_STRIPPER_H_
#define BRAVE_COMPONENTS_URL_FILTERING_STRIPPER_H_

#include <optional>

#include "base/containers/span.h"
#include "brave/components/url_filtering/schema.h"
#include "url/gurl.h"

namespace url_filtering {

enum class UrlStrippingClient {
  kUrlSanitizer,
  // Also strips conditional trackers, e.g. "mkt_tok" outside unsubscribe URLs.
  kQueryFilter,
};

// Removes from the query of |url| the params that |rules| block for |url|, plus
// client-specific ones. Other parts of |url| are kept untouched. Returns the
// new URL or std::nullopt if nothing was stripped.
std::optional<GURL> StripQueryParameter(const GURL& url,
                                        base::span<const schema::Rule> rules,
                                        UrlStrippingClient client);

}  // namespace url_filtering

#endif  // BRAVE_COMPONENTS_URL_FILTERING_STRIPPER_H_
