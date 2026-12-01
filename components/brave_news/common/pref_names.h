// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_NEWS_COMMON_PREF_NAMES_H_
#define BRAVE_COMPONENTS_BRAVE_NEWS_COMMON_PREF_NAMES_H_

#include "base/time/time.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_NEWS));

class PrefService;
class PrefRegistrySimple;

namespace brave_news {
namespace prefs {

inline constexpr char kNewTabPageShowToday[] =
    "brave.new_tab_page.show_brave_news";
inline constexpr char kBraveNewsSources[] = "brave.today.sources";
inline constexpr char kBraveNewsChannels[] = "brave.news.channels";
inline constexpr char kBraveNewsDirectFeeds[] = "brave.today.userfeeds";
inline constexpr char kBraveNewsIntroDismissed[] =
    "brave.today.intro_dismissed";
inline constexpr char kBraveNewsOptedIn[] = "brave.today.opted_in";
// Set when a user is automatically opted in by the kBraveNewsNewUserOptIn
// feature. Cleared 30 days post-install.
inline constexpr char kBraveNewsOptInTrial[] = "brave.news.opt_in_trial";
inline constexpr char kShouldShowToolbarButton[] =
    "brave.today.should_show_toolbar_button";
inline constexpr char kBraveNewsOpenArticlesInNewTab[] =
    "brave.news.open-articles-in-new-tab";

// Used to enable/disable Brave News via a policy.
inline constexpr char kBraveNewsDisabledByPolicy[] =
    "brave.news.disabled_by_policy";

// Dictionary value keys
inline constexpr char kBraveNewsDirectFeedsKeyTitle[] = "title";
inline constexpr char kBraveNewsDirectFeedsKeySource[] = "source";

// Subscription entries are stored as dictionaries:
//   kBraveNewsSources:     {<publisher_id>: {enabled: bool, changed_at: time}}
//   kBraveNewsDirectFeeds: {<id>: {source: url, title: str, changed_at: time}}
//   kBraveNewsChannels:    {<locale>: {<channel>: {subscribed: bool,
//                                                  changed_at: time}}}
// `changed_at` is serialized with base::TimeToValue().
//
// Removing an entry (unsubscribing from a channel, resetting a combined
// publisher to NOT_MODIFIED or unsubscribing from a direct feed) replaces it
// with a tombstone so the deletion can be synced:
//   {deleted: true, changed_at: time}
// Tombstones don't keep anything else, so a removed direct feed's URL isn't
// retained. They are dropped kTombstoneLifetime after the removal.
inline constexpr char kBraveNewsKeyChangedAt[] = "changed_at";
inline constexpr char kBraveNewsKeyDeleted[] = "deleted";
inline constexpr base::TimeDelta kTombstoneLifetime = base::Days(30);
inline constexpr char kBraveNewsSourcesKeyEnabled[] = "enabled";
inline constexpr char kBraveNewsChannelsKeySubscribed[] = "subscribed";

void RegisterProfilePrefs(PrefRegistrySimple* registry);

// Migrates subscription prefs from the legacy format (bare booleans and direct
// feeds without a `changed_at`) to the format described above. Entries that
// are migrated are given a `changed_at` of the current time. Also drops
// tombstones older than kTombstoneLifetime.
void MigrateProfilePrefs(PrefService* prefs);

}  // namespace prefs

bool IsEnabled(PrefService* prefs);

}  // namespace brave_news

#endif  // BRAVE_COMPONENTS_BRAVE_NEWS_COMMON_PREF_NAMES_H_
