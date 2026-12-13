/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_PUBLIC_ADS_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_PUBLIC_ADS_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "base/values.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"
#include "brave/components/brave_ads/core/public/ads_callback.h"
#include "brave/components/brave_ads/core/public/ads_observer.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_ADS));

class GURL;

namespace base {
class Time;
}  // namespace base

namespace brave_ads {

class AdsClient;

class Ads {
 public:
  Ads() = default;

  Ads(const Ads&) = delete;
  Ads& operator=(const Ads&) = delete;

  virtual ~Ads() = default;

  [[nodiscard]] static std::unique_ptr<Ads> CreateInstance(
      AdsClient& ads_client,
      const base::FilePath& database_path);

  virtual void AddObserver(std::unique_ptr<AdsObserver> ads_observer) = 0;

  virtual void SetSysInfo(mojom::SysInfoPtr mojom_sys_info) = 0;

  virtual void SetBuildChannel(
      mojom::BuildChannelInfoPtr mojom_build_channel) = 0;

  virtual void SetCommandLineSwitches(
      mojom::CommandLineSwitchesPtr mojom_command_line_switches) = 0;

  virtual void SetContentSettings(
      mojom::ContentSettingsPtr mojom_content_settings) = 0;

  // Called to initialize ads for the specified `mojom::WalletInfoPtr`.
  // `mojom_wallet` can be nullptr if there is no wallet. The callback takes one
  // argument - `bool` is set to `true` if successful otherwise `false`.
  virtual void Initialize(mojom::WalletInfoPtr mojom_wallet,
                          ResultCallback callback) = 0;

  // Called to shutdown ads. The callback takes one argument - `bool` is set to
  // `true` if successful otherwise `false`.
  virtual void Shutdown(ResultCallback callback) = 0;

  // Called to get internals. The callback takes one argument -
  // `base::ListValue` containing info of the obtained internals.
  virtual void GetInternals(GetInternalsCallback callback) = 0;

  // Called to get diagnostics to help identify issues, keyed by
  // `brave://ads-internals` tab. The callback takes one argument:
  // `base::DictValue` containing the obtained diagnostics.
  virtual void GetDiagnostics(GetDiagnosticsCallback callback) = 0;

  // Called to test whether `condition` matches the current value at
  // `pref_path`, for debugging condition matchers on brave://ads-internals.
  // If `test_value` is set, it's matched against instead of the real
  // value resolved from `pref_path`. The callback takes two arguments: the
  // resolved current value (or "Unknown" if `pref_path` could not be
  // resolved), and whether it matches ("Yes", "No", or "Invalid").
  virtual void EvaluateConditionMatcher(
      const std::string& pref_path,
      const std::string& condition,
      std::optional<std::string> test_value,
      EvaluateConditionMatcherCallback callback) = 0;

  // Called to get the statement of accounts. The callback takes one argument -
  // `mojom::StatementInfo` containing info of the obtained statement of
  // accounts.
  virtual void GetStatementOfAccounts(
      GetStatementOfAccountsCallback callback) = 0;

  // Called to parse and save new tab page ads. The callback takes one argument
  // - `bool` is set to `true` if successful otherwise `false`.
  virtual void ParseAndSaveNewTabPageAds(base::DictValue dict,
                                         ResultCallback callback) = 0;

  // Called to serve a new tab page ad. The callback takes one argument -
  // `NewTabPageAdInfo` containing the info for the ad.
  virtual void MaybeServeNewTabPageAd(
      MaybeServeNewTabPageAdCallback callback) = 0;

  // Called when a user views or interacts with a new tab page ad to trigger a
  // `mojom_ad_event_type` event for the specified `placement_id` and
  // `creative_instance_id`. `placement_id` should be a 128-bit random UUID in
  // the form of version 4. See RFC 4122, section 4.4. The same `placement_id`
  // generated for the viewed impression event should be used for all other
  // events for the same ad placement. The callback takes one argument - `bool`
  // is set to `true` if successful otherwise `false`. Must be called before the
  // `mojom::NewTabPageAdEventType::target_url` landing page is opened.
  virtual void TriggerNewTabPageAdEvent(
      const std::string& placement_id,
      const std::string& creative_instance_id,
      mojom::NewTabPageAdMetricType mojom_ad_metric_type,
      mojom::NewTabPageAdEventType mojom_ad_event_type,
      ResultCallback callback) = 0;

  // Called to get the notification ad specified by `placement_id`. The callback
  // takes one argument - `NotificationAdInfo` containing the info of the ad.
  virtual void MaybeGetNotificationAd(
      const std::string& placement_id,
      MaybeGetNotificationAdCallback callback) = 0;

  // Called when a user views or interacts with a notification ad or the ad
  // notification times out to trigger a `mojom_ad_event_type` event for the
  // specified `placement_id`. `placement_id` should be a 128-bit random UUID in
  // the form of version 4. See RFC 4122, section 4.4. The same `placement_id`
  // generated for the viewed impression event should be used for all other
  // events for the same ad placement. The callback takes one argument - `bool`
  // is set to `true` if successful otherwise `false`. Must be called before the
  // `mojom::NotificationAdEventType::target_url` landing page is opened.
  virtual void TriggerNotificationAdEvent(
      const std::string& placement_id,
      mojom::NotificationAdEventType mojom_ad_event_type,
      ResultCallback callback) = 0;

  // Called to get the search result ad specified by `placement_id`. The
  // callback takes one argument - `mojom::CreativeSearchResultAdInfoPtr`
  // containing the info of the search result ad.
  virtual void MaybeGetSearchResultAd(
      const std::string& placement_id,
      MaybeGetSearchResultAdCallback callback) = 0;

  // Called when a user views or interacts with a search result ad to trigger a
  // `mojom_ad_event_type` event for the ad specified in `mojom_creative_ad`.
  // The callback takes one argument - `bool` is set to `true` if successful
  // otherwise `false`. Must be called before the
  // `mojom::CreativeSearchResultAdInfo::target_url` landing page is opened.
  virtual void TriggerSearchResultAdEvent(
      mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
      mojom::SearchResultAdEventType mojom_ad_event_type,
      ResultCallback callback) = 0;

  // Called when a checkout or thank you page is eligible for order
  // extraction, passing the page's detected source language, if known. The
  // callback takes one argument - `mojom::OrderExtractionPatternsInfoPtr`.
  // Its `id`/`value` patterns are empty unless the matching
  // `should_extract_id`/`should_extract_value` is `true`. `url` must be
  // valid.
  virtual void MaybeGetOrderPatterns(
      int32_t tab_id,
      const GURL& url,
      std::optional<std::string> detected_language,
      MaybeGetOrderPatternsCallback callback) = 0;

  // Called to purge orphaned served ad events for the specified `mojom_ad_type`
  // before calling `MaybeServe*Ad`. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void PurgeOrphanedAdEventsForType(mojom::AdType mojom_ad_type,
                                            ResultCallback callback) = 0;

  // Called to get ad history for the given date range in descending order. The
  // callback takes one argument - a vector of `mojom::AdHistoryItemInfo`
  // containing the obtained ad history enriched with reaction state.
  virtual void GetAdHistory(base::Time from_time,
                            base::Time to_time,
                            GetAdHistoryForUICallback callback) = 0;

  // Called to like an ad. This is a toggle, so calling it again returns the
  // setting to the neutral state. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void ToggleLikeAd(mojom::ReactionInfoPtr mojom_reaction,
                            ResultCallback callback) = 0;

  // Called to dislike an ad. This is a toggle, so calling it again returns the
  // setting to the neutral state. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void ToggleDislikeAd(mojom::ReactionInfoPtr mojom_reaction,
                               ResultCallback callback) = 0;

  // Called to like a category. This is a toggle, so calling it again returns
  // the setting to the neutral state. The callback takes one argument - `bool`
  // is set to `true` if successful otherwise `false`.
  virtual void ToggleLikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                 ResultCallback callback) = 0;

  // Called to dislike a category. This is a toggle, so calling it again
  // returns the setting to the neutral state. The callback takes one argument -
  // `bool` is set to `true` if successful otherwise `false`.
  virtual void ToggleDislikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                    ResultCallback callback) = 0;

  // Called to save an ad for later viewing. This is a toggle, so calling it
  // again removes the ad from the saved list. The callback takes one argument -
  // `bool` is set to `true` if successful otherwise `false`.
  virtual void ToggleSaveAd(mojom::ReactionInfoPtr mojom_reaction,
                            ResultCallback callback) = 0;

  // Called to mark an ad as inappropriate. This is a toggle, so calling it
  // again unmarks the ad. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void ToggleMarkAdAsInappropriate(
      mojom::ReactionInfoPtr mojom_reaction,
      ResultCallback callback) = 0;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_PUBLIC_ADS_H_
