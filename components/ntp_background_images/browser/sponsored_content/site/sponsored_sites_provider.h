// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_PROVIDER_H_
#define BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_PROVIDER_H_

#include <string>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom-forward.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service.h"
#include "components/history/core/browser/history_service_observer.h"

class PrefService;

namespace history {
class HistoryService;
struct HistoryLastVisitResult;
}  // namespace history

namespace ntp_background_images {

// Provides the sponsored sites eligible for display on the new tab page.
class SponsoredSitesProvider : public NTPBackgroundImagesService::Observer,
                               public history::HistoryServiceObserver {
 public:
  SponsoredSitesProvider(PrefService& pref_service,
                         NTPBackgroundImagesService* background_images_service,
                         history::HistoryService& history_service);

  SponsoredSitesProvider(const SponsoredSitesProvider&) = delete;
  SponsoredSitesProvider& operator=(const SponsoredSitesProvider&) = delete;

  ~SponsoredSitesProvider() override;

  using GetSitesCallback =
      base::OnceCallback<void(std::vector<mojom::SponsoredSitePtr>)>;

  void GetSites(GetSitesCallback callback);

  void SetSitesUpdatedCallback(base::RepeatingClosure callback);

  bool HasPendingGenuineVisitQueriesForTesting() const {
    return history_task_tracker_.HasTrackedTasks() ||
           genuine_visit_revalidation_task_tracker_.HasTrackedTasks();
  }

 private:
  // NTPBackgroundImagesService::Observer:
  void OnSponsoredSitesDataDidUpdate() override;

  // history::HistoryServiceObserver:
  void OnHistoryDeletions(history::HistoryService* history_service,
                          const history::DeletionInfo& deletion_info) override;
  void HistoryServiceBeingDeleted(
      history::HistoryService* history_service) override;

  bool IsEligible() const;
  bool IsEnabled() const;
  bool IsNewTabPageAdsEnabled() const;
  bool IsRewardsWalletConnected() const;
  void QueryGenuineVisits(const std::vector<mojom::SponsoredSitePtr>& sites);
  void OnGenuineVisitQueried(const std::string& advertiser_domain,
                             history::HistoryLastVisitResult result);
  void RevalidateGenuineVisits();
  void OnGenuineVisitRevalidated(
      const std::string& advertiser_domain,
      std::vector<history::HistoryLastVisitResult> results);

  raw_ref<PrefService> pref_service_;
  raw_ptr<NTPBackgroundImagesService> background_images_service_;
  raw_ref<history::HistoryService> history_service_;
  base::CancelableTaskTracker history_task_tracker_;
  base::CancelableTaskTracker genuine_visit_revalidation_task_tracker_;
  base::flat_set<std::string> genuine_visit_domains_;
  base::RepeatingClosure updated_callback_;
  base::ScopedObservation<NTPBackgroundImagesService,
                          NTPBackgroundImagesService::Observer>
      ntp_background_images_service_observation_{this};
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      history_service_observation_{this};
  base::WeakPtrFactory<SponsoredSitesProvider> weak_factory_{this};
};

}  // namespace ntp_background_images

#endif  // BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_PROVIDER_H_
