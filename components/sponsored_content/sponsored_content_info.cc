/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sponsored_content/sponsored_content_info.h"

namespace sponsored_content {

SponsoredContentInfo::SponsoredContentInfo() = default;

SponsoredContentInfo::SponsoredContentInfo(SponsoredContentInfo&&) = default;

SponsoredContentInfo& SponsoredContentInfo::operator=(SponsoredContentInfo&&) =
    default;

SponsoredContentInfo::~SponsoredContentInfo() = default;

SponsoredContentInfo SponsoredContentInfo::Clone() const {
  SponsoredContentInfo clone;
  clone.new_tab_takeover_dict =
      new_tab_takeover_dict ? std::make_optional(new_tab_takeover_dict->Clone())
                            : std::nullopt;
  clone.site_dict =
      site_dict ? std::make_optional(site_dict->Clone()) : std::nullopt;
  clone.conversion_config_dict =
      conversion_config_dict
          ? std::make_optional(conversion_config_dict->Clone())
          : std::nullopt;
  return clone;
}

}  // namespace sponsored_content
