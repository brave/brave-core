/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "components/send_tab_to_self/entry_point_display_reason.h"

#include <optional>

namespace send_tab_to_self::internal {
namespace {

// We do not want to show any UI suggesting that the user signs into their
// account. There used to be an upstream flag that disabled this functionality,
// but it was removed. Even without the flag, we are not hitting either of these
// right now, but if the upstream code changes we'd still want to prevent the
// UI from showing.
std::optional<EntryPointDisplayReason> BraveFilterEntryPointDisplayReason(
    std::optional<EntryPointDisplayReason> reason) {
  if (reason == EntryPointDisplayReason::kInformNoTargetDevice ||
      reason == EntryPointDisplayReason::kOfferSignIn) {
    return std::nullopt;
  }
  return reason;
}

}  // namespace
}  // namespace send_tab_to_self::internal

#include <components/send_tab_to_self/entry_point_display_reason.cc>
