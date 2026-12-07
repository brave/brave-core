/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_pref_names.h"
#include "brave/components/ephemeral_storage/url_storage_checker.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "net/base/features.h"
#include "net/base/schemeful_site.h"
#include "net/base/url_util.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace ephemeral_storage {

namespace {

GURL GetFirstPartyStorageURL(const std::string& ephemeral_domain) {
  return GURL(base::StrCat({url::kHttpsScheme, "://", ephemeral_domain}));
}

base::Value GetFirstPartyStorageValueToCleanup(
    const GURL& url,
    const content::StoragePartitionConfig& storage_partition_config) {
  if (storage_partition_config.is_default()) {
    return base::Value(url.spec());
  }
  return base::Value(base::DictValue()
                         .Set("u", url.spec())
                         .Set("pd", storage_partition_config.partition_domain())
                         .Set("pn", storage_partition_config.partition_name()));
}

std::optional<std::pair<GURL, content::StoragePartitionConfig>>
GetFirstPartyStorageURLAndStoragePartitionConfig(
    const base::Value& value,
    content::BrowserContext* browser_context) {
  if (value.is_string()) {
    return std::make_pair(
        GURL(value.GetString()),
        content::StoragePartitionConfig::CreateDefault(browser_context));
  }
  if (!value.is_dict()) {
    return std::nullopt;
  }
  const auto& dict = value.GetDict();
  const std::string* url_spec = dict.FindString("u");
  const std::string* partition_domain = dict.FindString("pd");
  const std::string* partition_name = dict.FindString("pn");
  if (!url_spec || !partition_domain || !partition_name) {
    return std::nullopt;
  }
  return std::make_pair(
      GURL(*url_spec),
      content::StoragePartitionConfig::Create(
          browser_context, *partition_domain, *partition_name, false));
}

void CleanupFirstPartyStorageAreaAndBrowsingHistory(
    EphemeralStorageServiceDelegate& delegate,
    const GURL& url,
    const content::StoragePartitionConfig& storage_partition_config) {
  auto key = std::make_pair(std::string(url.host()), storage_partition_config);
  delegate.CleanupFirstPartyStorageArea(key);

  const auto auto_shred_mode = delegate.GetAutoShredMode(url);
  if (auto_shred_mode.has_value() &&
      auto_shred_mode.value() != brave_shields::mojom::AutoShredMode::NEVER &&
      delegate.IsShredBrowsingHistoryEnabled()) {
    // We should clean up the browsing history if shred for browsing
    // history is enabled
    delegate.CleanupTLDBrowsingHistory(key);
  }
}

}  // namespace

EphemeralStorageService::EphemeralStorageService(
    content::BrowserContext* context,
    HostContentSettingsMap* host_content_settings_map,
    std::unique_ptr<EphemeralStorageServiceDelegate> delegate)
    : context_(context),
      host_content_settings_map_(host_content_settings_map),
      delegate_(std::move(delegate)),
      prefs_(user_prefs::UserPrefs::Get(context_)) {
  DCHECK(context_);
  DCHECK(host_content_settings_map_);
  DCHECK(delegate_);
  DCHECK(prefs_);

  tld_ephemeral_area_keep_alive_ = base::Seconds(
      net::features::kBraveEphemeralStorageKeepAliveTimeInSeconds.Get());

  RegisterFirstWindowOpenedCallback(base::BindOnce(
      &EphemeralStorageService::ScheduleFirstPartyStorageAreasCleanupOnStartup,
      weak_ptr_factory_.GetWeakPtr()));
}

EphemeralStorageService::~EphemeralStorageService() = default;

void EphemeralStorageService::Shutdown() {
  for (const auto& pattern : patterns_to_cleanup_on_shutdown_) {
    host_content_settings_map_->SetContentSettingCustomScope(
        pattern, ContentSettingsPattern::Wildcard(),
        ContentSettingsType::COOKIES, CONTENT_SETTING_DEFAULT);
  }
  observer_list_.Clear();
  weak_ptr_factory_.InvalidateWeakPtrs();

  // Reset delegate early to ensure proper cleanup order.
  // This prevents the delegate from being destroyed later when dependent
  // services (like HistoryService) may have already been shut down.
  delegate_.reset();
}

base::WeakPtr<EphemeralStorageService> EphemeralStorageService::GetWeakPtr() {
  return weak_ptr_factory_.GetWeakPtr();
}

void EphemeralStorageService::CanEnable1PESForUrl(
    const GURL& url,
    base::OnceCallback<void(bool can_enable_1pes)> callback) const {
  if (!IsDefaultCookieSetting(url)) {
    std::move(callback).Run(false);
    return;
  }

  auto site_instance = content::SiteInstance::CreateForURL(context_, url);
  auto* storage_partition = context_->GetStoragePartition(site_instance.get());
  DCHECK(storage_partition);
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&UrlStorageChecker::StartCheck,
                     base::MakeRefCounted<UrlStorageChecker>(
                         *storage_partition, url, std::move(callback))));
}

void EphemeralStorageService::Set1PESEnabledForUrl(const GURL& url,
                                                   bool enable) {
  auto pattern = ContentSettingsPattern::FromURLNoWildcard(url);
  if (enable) {
    patterns_to_cleanup_on_shutdown_.insert(pattern);
  } else {
    patterns_to_cleanup_on_shutdown_.erase(pattern);
  }
  host_content_settings_map_->SetContentSettingCustomScope(
      pattern, ContentSettingsPattern::Wildcard(), ContentSettingsType::COOKIES,
      enable ? CONTENT_SETTING_SESSION_ONLY : CONTENT_SETTING_DEFAULT);
}

bool EphemeralStorageService::Is1PESEnabledForUrl(const GURL& url) const {
  content_settings::SettingInfo settings_info;
  return host_content_settings_map_->GetContentSetting(
             url, url, ContentSettingsType::COOKIES, &settings_info) ==
             CONTENT_SETTING_SESSION_ONLY &&
         !settings_info.primary_pattern.MatchesAllHosts();
}

void EphemeralStorageService::Enable1PESForUrlIfPossible(
    const GURL& url,
    base::OnceCallback<void(bool)> on_ready) {
  CanEnable1PESForUrl(
      url,
      base::BindOnce(&EphemeralStorageService::OnCanEnable1PESForUrl,
                     weak_ptr_factory_.GetWeakPtr(), url, std::move(on_ready)));
}

std::optional<base::UnguessableToken> EphemeralStorageService::Get1PESToken(
    const url::Origin& origin) {
  const GURL url(origin.GetURL());
  const std::string ephemeral_storage_domain =
      net::URLToEphemeralStorageDomain(url);
  std::optional<base::UnguessableToken> token;
  if (Is1PESEnabledForUrl(url)) {
    auto token_it = fpes_tokens_.find(ephemeral_storage_domain);
    if (token_it != fpes_tokens_.end()) {
      return token_it->second;
    }
    token = base::UnguessableToken::Create();
    fpes_tokens_[ephemeral_storage_domain] = *token;
  }
  return token;
}

void EphemeralStorageService::OnCanEnable1PESForUrl(
    const GURL& url,
    base::OnceCallback<void(bool)> on_ready,
    bool can_enable_1pes) {
  if (can_enable_1pes) {
    Set1PESEnabledForUrl(url, true);
  }
  std::move(on_ready).Run(can_enable_1pes);
}

bool EphemeralStorageService::IsDefaultCookieSetting(const GURL& url) const {
  ContentSettingsForOneType settings =
      host_content_settings_map_->GetSettingsForOneType(
          ContentSettingsType::COOKIES);

  for (const auto& setting : settings) {
    if (setting.primary_pattern.Matches(url) &&
        setting.secondary_pattern.Matches(url)) {
      return setting.source == content_settings::ProviderType::kDefaultProvider;
    }
  }

  return true;
}

void EphemeralStorageService::TLDEphemeralLifetimeCreated(
    const std::string& ephemeral_domain,
    const content::StoragePartitionConfig& storage_partition_config) {
  DVLOG(1) << __func__ << " " << ephemeral_domain << " "
           << storage_partition_config;
  const TLDEphemeralAreaKey key(ephemeral_domain, storage_partition_config);
  tld_ephemeral_areas_to_cleanup_.erase(key);
  FirstPartyStorageAreaInUse(ephemeral_domain, storage_partition_config);
}

void EphemeralStorageService::TLDEphemeralLifetimeDestroyed(
    const std::string& ephemeral_domain,
    const content::StoragePartitionConfig& storage_partition_config,
    bool shields_disabled_on_one_of_hosts,
    StorageCleanupMode cleanup_mode) {
  DVLOG(1) << __func__ << " " << ephemeral_domain << " "
           << storage_partition_config;
  const GURL url(GetFirstPartyStorageURL(ephemeral_domain));
  const auto auto_shred_mode = delegate_->GetAutoShredMode(url);

  // We should clean up the browsing history only if shred for browsing history
  // is enabled and the shred operation has been started manually or by the auto
  // shred feature.
  const bool cleanup_browsing_history_for_tld =
      (cleanup_mode == StorageCleanupMode::kImmediateShred ||
       (auto_shred_mode.has_value() &&
        auto_shred_mode.value() !=
            brave_shields::mojom::AutoShredMode::NEVER)) &&
      delegate_->IsShredBrowsingHistoryEnabled();

  const TLDEphemeralAreaKey key(ephemeral_domain, storage_partition_config);
  const bool cleanup_tld_ephemeral_area =
      !shields_disabled_on_one_of_hosts ||
      cleanup_mode != StorageCleanupMode::kDefault;
  const bool cleanup_first_party_storage_area =
      FirstPartyStorageAreaNotInUse(ephemeral_domain, storage_partition_config,
                                    shields_disabled_on_one_of_hosts,
                                    auto_shred_mode) ||
      cleanup_mode != StorageCleanupMode::kDefault;

  if (cleanup_mode == StorageCleanupMode::kOnExitShred &&
      cleanup_first_party_storage_area && auto_shred_mode.has_value() &&
      auto_shred_mode.value() ==
          brave_shields::mojom::AutoShredMode::APP_EXIT) {
    // In case of APP_EXIT mode we need to force commit the prefs right away to
    // make sure that they are saved before application exit.
    prefs_->CommitPendingWrite();
    return;
  }

  if (cleanup_mode != StorageCleanupMode::kDefault ||
      base::FeatureList::IsEnabled(
          net::features::kBraveEphemeralStorageKeepAlive)) {
    auto cleanup_timer = std::make_unique<base::OneShotTimer>();
    cleanup_timer->Start(
        FROM_HERE,
        cleanup_mode != StorageCleanupMode::kDefault
            ? base::Milliseconds(500)
            : tld_ephemeral_area_keep_alive_,
        base::BindOnce(&EphemeralStorageService::CleanupTLDEphemeralAreaByTimer,
                       weak_ptr_factory_.GetWeakPtr(), key,
                       cleanup_tld_ephemeral_area,
                       cleanup_first_party_storage_area,
                       cleanup_browsing_history_for_tld));
    tld_ephemeral_areas_to_cleanup_.emplace(key, std::move(cleanup_timer));
  } else {
    CleanupTLDEphemeralArea(key, cleanup_tld_ephemeral_area,
                            cleanup_first_party_storage_area,
                            cleanup_browsing_history_for_tld);
  }
}

void EphemeralStorageService::AddObserver(
    EphemeralStorageServiceObserver* observer) {
  observer_list_.AddObserver(observer);
}

void EphemeralStorageService::RemoveObserver(
    EphemeralStorageServiceObserver* observer) {
  observer_list_.RemoveObserver(observer);
}

#if BUILDFLAG(IS_ANDROID)
void EphemeralStorageService::TriggerCurrentAppStateNotification() {
  if (!delegate_) {
    // Shutdown() may have already run (e.g. a JNI call racing with profile
    // teardown) while this KeyedService is still alive.
    return;
  }

  // Register again, as on Android the EphemeralStorageService may remain alive
  // across multiple app states, requiring the callback to be re-registered.
  RegisterFirstWindowOpenedCallback(base::BindOnce(
      &EphemeralStorageService::ScheduleFirstPartyStorageAreasCleanupOnStartup,
      weak_ptr_factory_.GetWeakPtr()));

  delegate_->TriggerCurrentAppStateNotification();
}
#endif  // BUILDFLAG(IS_ANDROID)

void EphemeralStorageService::CleanupTLDFirstPartyStorage(
    const GURL& url,
    const content::StoragePartitionConfig& storage_partition_config,
    const bool enforced_by_user) {
  if (!delegate_) {
    // Shutdown() may have already run (e.g. a tab-bound caller racing with
    // profile teardown) while this KeyedService is still alive.
    return;
  }

  if (!base::FeatureList::IsEnabled(
          brave_shields::features::kBraveShredFeature)) {
    return;
  }

  if (!enforced_by_user &&
      delegate_->IsShieldsDisabledOnAnyHostMatchingDomainOf(url)) {
    // Do not start auto shred if shields is disabled on any host matching the
    // domain or ephemeral_domain is empty.
    return;
  }

  const auto ephemeral_domain = net::URLToEphemeralStorageDomain(url);
  delegate_->PrepareTabsForFirstPartyStorageCleanup(
      {std::move(ephemeral_domain)}, enforced_by_user);
}

bool EphemeralStorageService::IsScheduledForCleanup(
    const std::string& ephemeral_domain) {
  // Do nothing for OTR profile
  if (context_->IsOffTheRecord()) {
    return false;
  }

  for (const base::Value& area_to_cleanup :
       prefs_->GetList(kFirstPartyStorageOriginsToCleanup)) {
    const auto url_and_storage_partition_config =
        GetFirstPartyStorageURLAndStoragePartitionConfig(area_to_cleanup,
                                                         context_);
    if (!url_and_storage_partition_config) {
      continue;
    }

    const auto& [url, storage_partition_config] =
        *url_and_storage_partition_config;
    if (!url.is_valid()) {
      continue;
    }

    if (url == GetFirstPartyStorageURL(ephemeral_domain)) {
      return true;
    }
  }
  return false;
}

void EphemeralStorageService::FirstPartyStorageAreaInUse(
    const std::string& ephemeral_domain,
    const content::StoragePartitionConfig& storage_partition_config) {
  if (!base::FeatureList::IsEnabled(
          net::features::kBraveForgetFirstPartyStorage) &&
      !base::FeatureList::IsEnabled(
          net::features::kThirdPartyStoragePartitioning)) {
    return;
  }

  if (!context_->IsOffTheRecord()) {
    const GURL url(GetFirstPartyStorageURL(ephemeral_domain));
    const base::Value value_to_cleanup =
        GetFirstPartyStorageValueToCleanup(url, storage_partition_config);
    auto auto_shred_mode = delegate_->GetAutoShredMode(url);
    if (auto_shred_mode.has_value() &&
        auto_shred_mode.value() ==
            brave_shields::mojom::AutoShredMode::APP_EXIT) {
      return;
    }
    ScopedListPrefUpdate pref_update(prefs_,
                                     kFirstPartyStorageOriginsToCleanup);
    pref_update->EraseValue(value_to_cleanup);

    // Make sure to cancel the scheduled cleanup for this area.
    first_party_storage_areas_to_cleanup_on_startup_.EraseValue(
        value_to_cleanup);
  }
}

bool EphemeralStorageService::FirstPartyStorageAreaNotInUse(
    const std::string& ephemeral_domain,
    const content::StoragePartitionConfig& storage_partition_config,
    bool shields_disabled_on_one_of_hosts,
    const std::optional<brave_shields::mojom::AutoShredMode>& auto_shred_mode) {
  if (!base::FeatureList::IsEnabled(
          net::features::kBraveForgetFirstPartyStorage) &&
      !base::FeatureList::IsEnabled(
          net::features::kThirdPartyStoragePartitioning)) {
    return false;
  }

  const GURL url(GetFirstPartyStorageURL(ephemeral_domain));
  if (base::FeatureList::IsEnabled(
          net::features::kThirdPartyStoragePartitioning) &&
      Is1PESEnabledForUrl(url)) {
    return false;
  }

  if (shields_disabled_on_one_of_hosts) {
    // Don't cleanup first party storage if we saw a website that has shields
    // disabled.
    return false;
  }

  const auto forgetful_browser_enabled =
      !auto_shred_mode.has_value() &&
      host_content_settings_map_->GetContentSetting(
          url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE) ==
          CONTENT_SETTING_BLOCK;

  const bool auto_shred_mode_enabled =
      auto_shred_mode.has_value() &&
      (auto_shred_mode.value() ==
           brave_shields::mojom::AutoShredMode::LAST_TAB_CLOSED ||
       auto_shred_mode.value() ==
           brave_shields::mojom::AutoShredMode::APP_EXIT);

  if (!forgetful_browser_enabled && !auto_shred_mode_enabled) {
    return false;
  }

  if (!context_->IsOffTheRecord()) {
    ScopedListPrefUpdate pref_update(prefs_,
                                     kFirstPartyStorageOriginsToCleanup);
    pref_update->Append(
        GetFirstPartyStorageValueToCleanup(url, storage_partition_config));
  }
  return true;
}

void EphemeralStorageService::CleanupTLDEphemeralAreaByTimer(
    const TLDEphemeralAreaKey& key,
    bool cleanup_tld_ephemeral_area,
    bool cleanup_first_party_storage_area,
    bool cleanup_browsing_history_for_tld) {
  DVLOG(1) << __func__ << " " << key.first << " " << key.second;
  tld_ephemeral_areas_to_cleanup_.erase(key);
  CleanupTLDEphemeralArea(key, cleanup_tld_ephemeral_area,
                          cleanup_first_party_storage_area,
                          cleanup_browsing_history_for_tld);
}

void EphemeralStorageService::CleanupTLDEphemeralArea(
    const TLDEphemeralAreaKey& key,
    bool cleanup_tld_ephemeral_area,
    bool cleanup_first_party_storage_area,
    bool cleanup_browsing_history_for_tld) {
  DVLOG(1) << __func__ << " " << key.first << " " << key.second;
  if (cleanup_tld_ephemeral_area) {
    delegate_->CleanupTLDEphemeralArea(key);
  }
  fpes_tokens_.erase(key.first);
  if (cleanup_first_party_storage_area) {
    CleanupFirstPartyStorageArea(key);
  }
  if (cleanup_browsing_history_for_tld) {
    delegate_->CleanupTLDBrowsingHistory(key);
  }
  for (auto& observer : observer_list_) {
    observer.OnCleanupTLDEphemeralArea(key);
  }
}

void EphemeralStorageService::CleanupFirstPartyStorageArea(
    const TLDEphemeralAreaKey& key) {
  DVLOG(1) << __func__ << " " << key.first << " " << key.second;
  delegate_->CleanupFirstPartyStorageArea(key);
  if (!context_->IsOffTheRecord()) {
    const base::Value value_to_cleanup = GetFirstPartyStorageValueToCleanup(
        GetFirstPartyStorageURL(key.first), key.second);
    ScopedListPrefUpdate pref_update(prefs_,
                                     kFirstPartyStorageOriginsToCleanup);
    pref_update->EraseValue(value_to_cleanup);
  }
}

void EphemeralStorageService::ScheduleFirstPartyStorageAreasCleanupOnStartup() {
  DVLOG(1) << __func__;
  DCHECK(!context_->IsOffTheRecord());
  first_party_storage_areas_to_cleanup_on_startup_ =
      prefs_->GetList(kFirstPartyStorageOriginsToCleanup).Clone();

  first_party_storage_areas_startup_cleanup_timer_.Start(
      FROM_HERE,
      base::Seconds(
          net::features::
              kBraveForgetFirstPartyStorageStartupCleanupDelayInSeconds.Get()),
      base::BindOnce(&EphemeralStorageService::CleanupOnStartup,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EphemeralStorageService::CleanupOnStartup() {
  DCHECK(!context_->IsOffTheRecord());
  ScopedListPrefUpdate pref_update(prefs_, kFirstPartyStorageOriginsToCleanup);

  // Urls which have enabled auto shred option which requires to be cleaned on
  // startup
  auto list_to_cleanup = delegate_->GetCleanupOnStartupUrls();

  for (const auto& url_to_cleanup :
       first_party_storage_areas_to_cleanup_on_startup_) {
    const auto url_and_storage_partition_config =
        GetFirstPartyStorageURLAndStoragePartitionConfig(url_to_cleanup,
                                                         context_);
    pref_update->EraseValue(url_to_cleanup);
    if (!url_and_storage_partition_config) {
      continue;
    }
    const auto& [url, storage_partition_config] =
        *url_and_storage_partition_config;
    if (!url.is_valid()) {
      continue;
    }

    if (list_to_cleanup) {
      // Already covered by the saved pref list below, don't process it twice.
      list_to_cleanup->EraseValue(base::Value(url.spec()));
    }

    CleanupFirstPartyStorageAreaAndBrowsingHistory(*delegate_, url,
                                                   storage_partition_config);
  }

  first_party_storage_areas_to_cleanup_on_startup_.clear();

  if (list_to_cleanup) {
    for (const auto& url_to_cleanup : *list_to_cleanup) {
      const auto url_and_storage_partition_config =
          GetFirstPartyStorageURLAndStoragePartitionConfig(url_to_cleanup,
                                                           context_);
      if (!url_and_storage_partition_config) {
        continue;
      }
      const auto& [url, storage_partition_config] =
          *url_and_storage_partition_config;
      if (!url.is_valid()) {
        continue;
      }

      CleanupFirstPartyStorageAreaAndBrowsingHistory(*delegate_, url,
                                                     storage_partition_config);
    }
  }
}

void EphemeralStorageService::RegisterFirstWindowOpenedCallback(
    base::OnceClosure callback) {
  if (!base::FeatureList::IsEnabled(
          net::features::kBraveForgetFirstPartyStorage) ||
      context_->IsOffTheRecord()) {
    return;
  }

  delegate_->RegisterFirstWindowOpenedCallback(std::move(callback));
}

size_t EphemeralStorageService::FireCleanupTimersForTesting() {
  std::vector<base::OneShotTimer*> timers;
  for (const auto& areas_to_cleanup : tld_ephemeral_areas_to_cleanup_) {
    timers.push_back(areas_to_cleanup.second.get());
  }
  for (auto* timer : timers) {
    timer->FireNow();
  }
  const size_t first_party_storage_areas_to_cleanup_count =
      first_party_storage_areas_to_cleanup_on_startup_.size();
  if (first_party_storage_areas_startup_cleanup_timer_.IsRunning()) {
    first_party_storage_areas_startup_cleanup_timer_.FireNow();
  }
  DCHECK(first_party_storage_areas_to_cleanup_on_startup_.empty());
  return timers.size() + first_party_storage_areas_to_cleanup_count;
}

}  // namespace ephemeral_storage
