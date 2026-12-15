/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_INFO_H_
#define BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_INFO_H_

#include <optional>

#include "base/values.h"

namespace sponsored_content {

// Result of reading the sponsored content component's JSON files in a single
// `ThreadPool` round trip.
struct SponsoredContentInfo final {
  SponsoredContentInfo();

  SponsoredContentInfo(const SponsoredContentInfo&) = delete;
  SponsoredContentInfo& operator=(const SponsoredContentInfo&) = delete;

  SponsoredContentInfo(SponsoredContentInfo&&);
  SponsoredContentInfo& operator=(SponsoredContentInfo&&);

  ~SponsoredContentInfo();

  // Explicit deep copy, since the copy constructor is deleted to avoid an
  // accidental copy of potentially large JSON content elsewhere.
  SponsoredContentInfo Clone() const;

  std::optional<base::DictValue> new_tab_takeover_dict;
  std::optional<base::DictValue> site_dict;
  std::optional<base::DictValue> conversion_config_dict;
};

}  // namespace sponsored_content

#endif  // BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_INFO_H_
