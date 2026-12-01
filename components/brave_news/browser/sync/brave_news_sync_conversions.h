// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_CONVERSIONS_H_
#define BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_CONVERSIONS_H_

#include <string>

#include "base/containers/flat_map.h"
#include "base/time/time.h"
#include "brave/components/sync/protocol/brave_news_specifics.pb.h"

class PrefService;

// Converts between the Brave News subscription prefs (see
// brave/components/brave_news/common/pref_names.h for their format) and
// BraveNewsSubscriptionSpecifics, one per subscription.
namespace brave_news {

using SubscriptionSpecifics = sync_pb::BraveNewsSubscriptionSpecifics;

// Maps storage keys to subscriptions. Sorted, so that every device iterates
// subscriptions in the same order.
using SubscriptionMap = base::flat_map<std::string, SubscriptionSpecifics>;

// Returns whether |specifics| identifies a subscription and is well formed.
bool IsValidSubscription(const SubscriptionSpecifics& specifics);

// Returns the storage key (also used as the client tag) for |specifics|, which
// is derived from what identifies the subscription. Must only be called with a
// valid subscription.
std::string GetSubscriptionStorageKey(const SubscriptionSpecifics& specifics);

// Returns when |specifics| was last changed, or a null base::Time if it has no
// timestamp.
base::Time GetSubscriptionChangedAt(const SubscriptionSpecifics& specifics);

// Returns whether |a| and |b| hold the same data.
bool AreSubscriptionsEqual(const SubscriptionSpecifics& a,
                           const SubscriptionSpecifics& b);

// Reads every subscription from |prefs|. Malformed entries are skipped.
SubscriptionMap ReadSubscriptionsFromPrefs(const PrefService& prefs);

// Stores |specifics| in |prefs|, replacing any entry for the same
// subscription. Must only be called with a valid subscription.
void WriteSubscriptionToPrefs(PrefService& prefs,
                              const SubscriptionSpecifics& specifics);

// Removes the entry for the subscription identified by |specifics| from
// |prefs|.
void RemoveSubscriptionFromPrefs(PrefService& prefs,
                                 const SubscriptionSpecifics& specifics);

// Merges direct feeds in |prefs| which have the same URL, as happens when
// the feed was added on several devices. Every device converges on the lowest
// id, which keeps the most recently changed data; the others are removed.
void DeduplicateDirectFeeds(PrefService& prefs);

}  // namespace brave_news

#endif  // BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_CONVERSIONS_H_
