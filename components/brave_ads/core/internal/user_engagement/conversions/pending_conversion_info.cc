/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/conversions/pending_conversion_info.h"

namespace brave_ads {

PendingConversionInfo::PendingConversionInfo() = default;

PendingConversionInfo::PendingConversionInfo(PendingConversionInfo&&) noexcept =
    default;

PendingConversionInfo& PendingConversionInfo::operator=(
    PendingConversionInfo&&) noexcept = default;

PendingConversionInfo::~PendingConversionInfo() = default;

}  // namespace brave_ads
