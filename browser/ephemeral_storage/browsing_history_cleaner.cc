/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ephemeral_storage/browsing_history_cleaner.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/history/web_history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sync/sync_service_factory.h"
#include "net/base/url_util.h"

namespace ephemeral_storage {

BrowsingHistoryCleaner::BrowsingHistoryCleaner(
    Profile* profile,
    history::HistoryService* history_service,
    syncer::SyncService* sync_service)
    : profile_(profile) {
  CHECK(history_service);
  CHECK(sync_service);
  // No device tracker is needed as the service is not used to call
  // `GetAllSyncedClientsGroupedByName`.
  browsing_history_service_ = std::make_unique<history::BrowsingHistoryService>(
      this, history_service, WebHistoryServiceFactory::GetForProfile(profile),
      sync_service, /*device_info_tracker=*/nullptr,
      /*critical_action_provider=*/nullptr);
}

BrowsingHistoryCleaner::~BrowsingHistoryCleaner() = default;

void BrowsingHistoryCleaner::CleanupBrowsingHistoryForArea(
    const std::string& ephemeral_domain,
    const std::string& search_text) {
  if (ephemeral_domain.empty() || search_text.empty()) {
    return;
  }
  // Queue the query
  queries_.emplace_back(base::BindOnce(&BrowsingHistoryCleaner::CleanupQuery,
                                       weak_factory_.GetWeakPtr(),
                                       ephemeral_domain, search_text));
  if (queries_.size() > 1) {
    return;
  }
  std::move(queries_.front()).Run();
}

void BrowsingHistoryCleaner::CleanupQuery(const std::string& ephemeral_domain,
                                          const std::string& search_text) {
  in_flight_ephemeral_domain_ = ephemeral_domain;
  history::QueryOptions options;
  options.max_count = 0;
  options.matching_algorithm = query_parser::MatchingAlgorithm::DEFAULT;
  options.duplicate_policy = history::QueryOptions::KEEP_ALL_DUPLICATES;
  browsing_history_service_->QueryHistory(
      base::UTF8ToUTF16(base::ToLowerASCII(search_text)), options);
}

void BrowsingHistoryCleaner::OnRemoveRequestCompleted() {
  // Clean the queue from the completed queries
  queries_.erase(
      std::remove_if(queries_.begin(), queries_.end(),
                     [](const auto& query) { return query.is_null(); }),
      queries_.end());
  if (!queries_.empty()) {
    // Run the next query in the queue.
    std::move(queries_.front()).Run();
    return;
  }

  if (on_query_complete_callback_for_testing_) {
    std::move(on_query_complete_callback_for_testing_).Run();
  }
}

void BrowsingHistoryCleaner::OnQueryComplete(
    const HistoryEntryRequests& query_results,
    const history::BrowsingHistoryService::QueryResultsInfo& query_results_info,
    base::OnceClosure continuation_closure) {
  HistoryEntryRequests list_to_remove;
  for (const auto& entry : query_results) {
    // `entry` can represent multiple same-day, same-host URLs merged together
    // by `BrowsingHistoryService::GroupSimilarVisits()`, tracked via separate
    // keys in |all_timestamps|. `BrowsingHistoryService::RemoveVisits` only
    // expires the first URL it finds in that map, so split each match into its
    // own single-URL `HistoryEntry` to make sure every matching URL actually
    // gets removed.
    for (const auto& [url, timestamps] : entry.all_timestamps) {
      // The query is a plain text search, so it also matches URLs outside of
      // the area being cleaned (other ports on the same host, for instance).
      if (net::URLToEphemeralStorageDomain(url) !=
          in_flight_ephemeral_domain_) {
        continue;
      }
      auto& split_entry = list_to_remove.emplace_back(entry);
      split_entry.url = url;
      split_entry.all_timestamps = {{url, timestamps}};
    }
  }

  browsing_history_service_->RemoveVisits(list_to_remove);
}

void BrowsingHistoryCleaner::OnRemoveVisitsComplete() {
  OnRemoveRequestCompleted();
}

void BrowsingHistoryCleaner::OnRemoveVisitsFailed() {
  OnRemoveRequestCompleted();
}

Profile* BrowsingHistoryCleaner::GetProfile() {
  return profile_;
}

void BrowsingHistoryCleaner::SetOnQueryCompleteCallbackForTesting(  // IN-TEST
    base::OnceClosure callback) {
  on_query_complete_callback_for_testing_ = std::move(callback);
}

}  // namespace ephemeral_storage
