/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/ads_impl.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/trace_event/trace_event.h"
#include "brave/components/brave_ads/core/internal/ads_core/ads_core_util.h"
#include "brave/components/brave_ads/core/internal/ads_internals/ads_internals_util.h"
#include "brave/components/brave_ads/core/internal/ads_notifier_manager.h"
#include "brave/components/brave_ads/core/internal/common/logging_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_id_extraction_request_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_value_extraction_request_info.h"
#include "brave/components/brave_ads/core/internal/creatives/notification_ads/notification_ad_manager.h"
#include "brave/components/brave_ads/core/internal/database/database_maintenance.h"
#include "brave/components/brave_ads/core/internal/database/database_manager.h"
#include "brave/components/brave_ads/core/internal/diagnostics/diagnostic_manager.h"
#include "brave/components/brave_ads/core/internal/history/ad_history_manager.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ads_client/ads_client.h"
#include "brave/components/brave_ads/core/public/ads_constants.h"

namespace brave_ads {

AdsImpl::AdsImpl(AdsClient& ads_client,
                 const base::FilePath& database_path,
                 std::unique_ptr<TokenGeneratorInterface> token_generator)
    : global_state_(ads_client, database_path, std::move(token_generator)),
      database_maintenance_(std::make_unique<database::Maintenance>()) {}

AdsImpl::~AdsImpl() = default;

void AdsImpl::AddObserver(std::unique_ptr<AdsObserver> observer) {
  // `AdsNotifierManager` takes ownership of `observer`.
  AdsNotifierManager::GetInstance().AddObserver(std::move(observer));
}

void AdsImpl::SetSysInfo(mojom::SysInfoPtr mojom_sys_info) {
  GlobalState::GetInstance()->SysInfo().device_id = mojom_sys_info->device_id;
}

void AdsImpl::SetBuildChannel(mojom::BuildChannelInfoPtr mojom_build_channel) {
  auto& build_channel = GlobalState::GetInstance()->BuildChannel();
  build_channel.is_release = mojom_build_channel->is_release;
  build_channel.name = mojom_build_channel->name;
}

void AdsImpl::SetCommandLineSwitches(
    mojom::CommandLineSwitchesPtr mojom_command_line_switches) {
  auto& command_line_switches =
      GlobalState::GetInstance()->CommandLineSwitches();
  command_line_switches.should_debug =
      mojom_command_line_switches->should_debug;
  command_line_switches.did_override_from_command_line =
      mojom_command_line_switches->did_override_from_command_line;
  command_line_switches.environment_type =
      mojom_command_line_switches->environment_type;
  command_line_switches.ads_uuids = mojom_command_line_switches->ads_uuids;
}

void AdsImpl::SetContentSettings(
    mojom::ContentSettingsPtr mojom_content_settings) {
  auto& content_settings = GlobalState::GetInstance()->ContentSettings();
  content_settings.allow_javascript = mojom_content_settings->allow_javascript;
}

void AdsImpl::Initialize(mojom::WalletInfoPtr mojom_wallet,
                         ResultCallback callback) {
  BLOG(1, "Initializing ads");

  TRACE_EVENT_BEGIN(kTraceEventCategory, "AdsImpl::Initialize",
                    perfetto::Track::FromPointer(this));

  if (is_initialized_) {
    BLOG(0, "Already initialized ads");
    TRACE_EVENT_END(kTraceEventCategory, perfetto::Track::FromPointer(this),
                    "success", false);
    return std::move(callback).Run(/*success=*/false);
  }

  ads_initializer_.Initialize(
      std::move(mojom_wallet),
      base::BindOnce(&AdsImpl::InitializeCallback, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void AdsImpl::Shutdown(ResultCallback callback) {
  if (!is_initialized_) {
    BLOG(0, "Shutdown failed as not initialized");
    return std::move(callback).Run(/*success=*/false);
  }

  is_initialized_ = false;

  NotificationAdManager::GetInstance().RemoveAll(/*should_close=*/true);

  DatabaseManager::GetInstance().Shutdown(std::move(callback));
}

void AdsImpl::GetInternals(GetInternalsCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(&AdsImpl::GetInternals,
                                          weak_factory_.GetWeakPtr(),
                                          std::move(callback)));
  }

  BuildAdsInternals(std::move(callback));
}

void AdsImpl::GetDiagnostics(GetDiagnosticsCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(&AdsImpl::GetDiagnostics,
                                          weak_factory_.GetWeakPtr(),
                                          std::move(callback)));
  }

  DiagnosticManager::GetInstance().GetDiagnostics(std::move(callback));
}

void AdsImpl::EvaluateConditionMatcher(
    const std::string& pref_path,
    const std::string& condition,
    std::optional<std::string> test_value,
    EvaluateConditionMatcherCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::EvaluateConditionMatcher, weak_factory_.GetWeakPtr(),
        pref_path, condition, test_value, std::move(callback)));
  }

  DiagnosticManager::EvaluateConditionMatcher(pref_path, condition, test_value,
                                              std::move(callback));
}

void AdsImpl::GetStatementOfAccounts(GetStatementOfAccountsCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(&AdsImpl::GetStatementOfAccounts,
                                          weak_factory_.GetWeakPtr(),
                                          std::move(callback)));
  }

  GetAccount().GetStatement(std::move(callback));
}

void AdsImpl::ParseAndSaveNewTabPageAds(base::DictValue dict,
                                        ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::ParseAndSaveNewTabPageAds, weak_factory_.GetWeakPtr(),
        std::move(dict), std::move(callback)));
  }

  GetAdHandler().ParseAndSaveNewTabPageAds(std::move(dict),
                                           std::move(callback));
}

void AdsImpl::MaybeServeNewTabPageAd(MaybeServeNewTabPageAdCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(&AdsImpl::MaybeServeNewTabPageAd,
                                          weak_factory_.GetWeakPtr(),
                                          std::move(callback)));
  }

  GetAdHandler().MaybeServeNewTabPageAd(std::move(callback));
}

void AdsImpl::TriggerNewTabPageAdEvent(
    const std::string& placement_id,
    const std::string& creative_instance_id,
    mojom::NewTabPageAdMetricType mojom_ad_metric_type,
    mojom::NewTabPageAdEventType mojom_ad_event_type,
    ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::TriggerNewTabPageAdEvent, weak_factory_.GetWeakPtr(),
        placement_id, creative_instance_id, mojom_ad_metric_type,
        mojom_ad_event_type, std::move(callback)));
  }

  UpdateReportMetricState(creative_instance_id, mojom_ad_metric_type);

  GetAdHandler().TriggerNewTabPageAdEvent(placement_id, creative_instance_id,
                                          mojom_ad_event_type,
                                          std::move(callback));
}

void AdsImpl::MaybeGetNotificationAd(const std::string& placement_id,
                                     MaybeGetNotificationAdCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(&AdsImpl::MaybeGetNotificationAd,
                                          weak_factory_.GetWeakPtr(),
                                          placement_id, std::move(callback)));
  }

  std::move(callback).Run(
      NotificationAdManager::GetInstance().MaybeGetForPlacementId(
          placement_id));
}

void AdsImpl::TriggerNotificationAdEvent(
    const std::string& placement_id,
    mojom::NotificationAdEventType mojom_ad_event_type,
    ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::TriggerNotificationAdEvent, weak_factory_.GetWeakPtr(),
        placement_id, mojom_ad_event_type, std::move(callback)));
  }

  GetAdHandler().TriggerNotificationAdEvent(placement_id, mojom_ad_event_type,
                                            std::move(callback));
}

void AdsImpl::MaybeGetSearchResultAd(const std::string& placement_id,
                                     MaybeGetSearchResultAdCallback callback) {
  if (task_queue_.should_queue()) {
    task_queue_.Add(base::BindOnce(&AdsImpl::MaybeGetSearchResultAd,
                                   weak_factory_.GetWeakPtr(), placement_id,
                                   std::move(callback)));
    return;
  }

  std::optional<mojom::CreativeSearchResultAdInfoPtr> ad =
      GetAdHandler().MaybeGetSearchResultAd(placement_id);
  std::move(callback).Run(ad ? std::move(*ad)
                             : mojom::CreativeSearchResultAdInfoPtr());
}

void AdsImpl::TriggerSearchResultAdEvent(
    mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
    mojom::SearchResultAdEventType mojom_ad_event_type,
    ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(
        base::BindOnce(&AdsImpl::TriggerSearchResultAdEvent,
                       weak_factory_.GetWeakPtr(), std::move(mojom_creative_ad),
                       mojom_ad_event_type, std::move(callback)));
  }

  GetAdHandler().TriggerSearchResultAdEvent(
      std::move(mojom_creative_ad), mojom_ad_event_type, std::move(callback));
}

void AdsImpl::MaybeGetOrderPatterns(
    int32_t tab_id,
    const GURL& url,
    std::optional<std::string> detected_language,
    MaybeGetOrderPatternsCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::MaybeGetOrderPatterns, weak_factory_.GetWeakPtr(), tab_id,
        url, std::move(detected_language), std::move(callback)));
  }

  GetAdHandler().MaybeGetOrderPatterns(
      tab_id, url, std::move(detected_language),
      base::BindOnce(
          [](MaybeGetOrderPatternsCallback callback,
             OrderIdExtractionRequestInfo order_id_extraction_request,
             OrderValueExtractionRequestInfo order_value_extraction_request) {
            mojom::OrderExtractionPatternsInfoPtr order_extraction_patterns =
                mojom::OrderExtractionPatternsInfo::New();
            order_extraction_patterns->id =
                std::move(order_id_extraction_request.extraction_patterns);
            order_extraction_patterns->should_extract_id =
                order_id_extraction_request.should_extract;
            order_extraction_patterns->value =
                std::move(order_value_extraction_request.extraction_patterns);
            order_extraction_patterns->should_extract_value =
                order_value_extraction_request.should_extract;
            order_extraction_patterns->id_extraction_campaign_ids =
                std::move(order_id_extraction_request.campaign_ids);
            order_extraction_patterns->value_extraction_campaign_ids =
                std::move(order_value_extraction_request.campaign_ids);
            std::move(callback).Run(std::move(order_extraction_patterns));
          },
          std::move(callback)));
}

void AdsImpl::PurgeOrphanedAdEventsForType(mojom::AdType mojom_ad_type,
                                           ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::PurgeOrphanedAdEventsForType, weak_factory_.GetWeakPtr(),
        mojom_ad_type, std::move(callback)));
  }

  PurgeOrphanedAdEvents(
      mojom_ad_type,
      base::BindOnce(
          [](mojom::AdType mojom_ad_type, ResultCallback callback,
             bool success) {
            if (!success) {
              BLOG(0,
                   "Failed to purge orphaned ad events for " << mojom_ad_type);
            } else {
              BLOG(1, "Purged orphaned ad events for " << mojom_ad_type);
            }

            std::move(callback).Run(success);
          },
          mojom_ad_type, std::move(callback)));
}

void AdsImpl::GetAdHistory(base::Time from_time,
                           base::Time to_time,
                           GetAdHistoryForUICallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(&AdsImpl::GetAdHistory,
                                          weak_factory_.GetWeakPtr(), from_time,
                                          to_time, std::move(callback)));
  }

  AdHistoryManager::GetForUI(from_time, to_time, std::move(callback));
}

void AdsImpl::ToggleLikeAd(mojom::ReactionInfoPtr mojom_reaction,
                           ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(
        base::BindOnce(&AdsImpl::ToggleLikeAd, weak_factory_.GetWeakPtr(),
                       std::move(mojom_reaction), std::move(callback)));
  }

  GetReactions().ToggleLikeAd(std::move(mojom_reaction), std::move(callback));
}

void AdsImpl::ToggleDislikeAd(mojom::ReactionInfoPtr mojom_reaction,
                              ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(
        base::BindOnce(&AdsImpl::ToggleDislikeAd, weak_factory_.GetWeakPtr(),
                       std::move(mojom_reaction), std::move(callback)));
  }

  GetReactions().ToggleDislikeAd(std::move(mojom_reaction),
                                 std::move(callback));
}

void AdsImpl::ToggleLikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(
        base::BindOnce(&AdsImpl::ToggleLikeSegment, weak_factory_.GetWeakPtr(),
                       std::move(mojom_reaction), std::move(callback)));
  }

  GetReactions().ToggleLikeSegment(std::move(mojom_reaction),
                                   std::move(callback));
}

void AdsImpl::ToggleDislikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                   ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::ToggleDislikeSegment, weak_factory_.GetWeakPtr(),
        std::move(mojom_reaction), std::move(callback)));
  }

  GetReactions().ToggleDislikeSegment(std::move(mojom_reaction),
                                      std::move(callback));
}

void AdsImpl::ToggleSaveAd(mojom::ReactionInfoPtr mojom_reaction,
                           ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(
        base::BindOnce(&AdsImpl::ToggleSaveAd, weak_factory_.GetWeakPtr(),
                       std::move(mojom_reaction), std::move(callback)));
  }

  GetReactions().ToggleSaveAd(std::move(mojom_reaction), std::move(callback));
}

void AdsImpl::ToggleMarkAdAsInappropriate(mojom::ReactionInfoPtr mojom_reaction,
                                          ResultCallback callback) {
  if (task_queue_.should_queue()) {
    return task_queue_.Add(base::BindOnce(
        &AdsImpl::ToggleMarkAdAsInappropriate, weak_factory_.GetWeakPtr(),
        std::move(mojom_reaction), std::move(callback)));
  }

  GetReactions().ToggleMarkAdAsInappropriate(std::move(mojom_reaction),
                                             std::move(callback));
}

///////////////////////////////////////////////////////////////////////////////

void AdsImpl::InitializeCallback(ResultCallback callback, bool success) {
  TRACE_EVENT_END(kTraceEventCategory, perfetto::Track::FromPointer(this),
                  "success", success);

  if (!success) {
    BLOG(0, "Failed to initialize ads");
    return std::move(callback).Run(/*success=*/false);
  }

  BLOG(1, "Successfully initialized ads");

  is_initialized_ = true;

  // Flush any queued tasks that occurred during initialization.
  task_queue_.FlushAndStopQueueing();

  std::move(callback).Run(/*success=*/true);
}

}  // namespace brave_ads
