/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_CHROMIUM_SRC_COMPONENTS_SYNC_BASE_PREF_NAMES_H_
#define BRAVE_CHROMIUM_SRC_COMPONENTS_SYNC_BASE_PREF_NAMES_H_

#include <components/sync/base/pref_names.h>  // IWYU pragma: export

namespace syncer::prefs::internal {
inline constexpr char kSyncAIChat[] = "sync.ai_chat";
inline constexpr char kSyncBraveNews[] = "sync.brave_news";
}  // namespace syncer::prefs::internal

#endif  // BRAVE_CHROMIUM_SRC_COMPONENTS_SYNC_BASE_PREF_NAMES_H_
