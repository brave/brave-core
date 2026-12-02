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

}  // namespace sponsored_content
