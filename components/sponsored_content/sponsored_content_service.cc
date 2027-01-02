/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sponsored_content/sponsored_content_service.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_component_updater/browser/brave_on_demand_updater.h"
#include "brave/components/sponsored_content/sponsored_content_component_installer.h"
#include "brave/components/sponsored_content/sponsored_content_component_public_keys.h"
#include "brave/components/sponsored_content/sponsored_content_country_code.h"
#include "brave/components/sponsored_content/sponsored_content_features.h"
#include "brave/components/sponsored_content/sponsored_content_on_demand_update.h"
#include "components/component_updater/component_updater_service.h"
#include "components/crx_file/id_util.h"
#include "components/variations/pref_names.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

namespace sponsored_content {

namespace {

constexpr char kNewTabTakeoverJsonFilename[] = "campaigns.json";

constexpr char kSiteJsonFilename[] = "tiles.json";

constexpr char kConversionConfigJsonFilename[] = "conversion-config.json";

constexpr base::TimeDelta kMinComponentUpdateCheckAfter = base::Minutes(1);

// Clamps `features::kComponentUpdateCheckAfter`'s Finch value to this, so a
// misconfigured value cannot reschedule the update check in a tight loop.
base::TimeDelta GetComponentUpdateCheckAfter() {
  return std::max(features::kComponentUpdateCheckAfter.Get(),
                  kMinComponentUpdateCheckAfter);
}

}  // namespace

SponsoredContentService::SponsoredContentService(
    variations::VariationsService* variations_service,
    component_updater::ComponentUpdateService* component_update_service)
    : variations_service_(variations_service),
      component_update_service_(component_update_service) {}

SponsoredContentService::SponsoredContentService(
    variations::VariationsService* variations_service,
    component_updater::ComponentUpdateService* component_update_service,
    PrefService& local_state)
    : SponsoredContentService(variations_service, component_update_service) {
  pref_change_registrar_.Init(&local_state);
  // Not a `WeakPtr` from `weak_factory_`, which gets invalidated while
  // observers remain; `StartTearDown()` resets `pref_change_registrar_`.
  pref_change_registrar_.Add(
      variations::prefs::kVariationsCountry,
      base::BindRepeating(
          &SponsoredContentService::OnVariationsCountryPrefChanged,
          base::Unretained(this)));
}

SponsoredContentService::~SponsoredContentService() = default;

void SponsoredContentService::StartTearDown() {
  pref_change_registrar_.Reset();

  // Otherwise the already-scheduled timer could still fire and call into
  // `component_update_service_` after it is cleared below.
  update_check_callback_.Reset();
  update_check_timer_.Stop();

  component_update_service_ = nullptr;
  variations_service_ = nullptr;
}

void SponsoredContentService::AddObserver(
    SponsoredContentServiceObserver* const observer) {
  CHECK(observer);

  if (observers_.HasObserver(observer)) {
    // Already observing with sponsored content already loaded. Notify it,
    // rather than making this caller wait for the next update check.
    NotifyNewObserverOfExistingContent(observer);
    return;
  }

  const bool was_empty = observers_.empty();

  observers_.AddObserver(observer);

  if (was_empty) {
    RegisterSponsoredContentComponent();
  } else {
    // Component already registered and loaded by another observer. Notify
    // only the new observer, not every already-up-to-date observer too.
    NotifyNewObserverOfExistingContent(observer);
  }
}

void SponsoredContentService::AddObserverForOverridePath(
    SponsoredContentServiceObserver* const observer) {
  CHECK(observer);

  if (!observers_.HasObserver(observer)) {
    observers_.AddObserver(observer);
  }
}

void SponsoredContentService::RemoveObserver(
    SponsoredContentServiceObserver* const observer) {
  CHECK(observer);

  observers_.RemoveObserver(observer);

  if (observers_.empty()) {
    UnregisterSponsoredContentComponent();
  }
}

const std::optional<std::string>& SponsoredContentService::GetComponentId()
    const {
  return component_id_;
}

void SponsoredContentService::RegisterSponsoredContentComponent() {
  if (!component_update_service_) {
    // Torn down. Returns early rather than mutating state and scheduling an
    // update check timer that would later call into the component updater.
    return;
  }

  if (brave_component_updater::BraveOnDemandUpdater::GetInstance()
          ->is_component_update_disabled()) {
    // Matches `RegisterSponsoredContentComponentInstaller`'s own no-op, so
    // `component_id_` never claims a registration that never happened.
    return;
  }

  const std::string variations_country_code = GetCountryCode();
  const std::optional<ComponentPublicKeySHA256> public_key_sha256 =
      MaybeGetComponentPublicKeySHA256(variations_country_code);
  if (!public_key_sha256) {
    // No component is available for this country.
    return;
  }

  const std::string component_id =
      crx_file::id_util::GenerateIdFromHash(*public_key_sha256);

  if (component_id_ == component_id) {
    // Component already loaded. Replay the callback so observers added after
    // the initial load still receive the sponsored content.
    if (installed_dir_) {
      LoadAndNotifyContent(*installed_dir_);
    }
    return;
  }

  if (component_id_) {
    UnregisterSponsoredContentComponent();
  }
  component_id_ = component_id;

  VLOG(6) << "Registering Sponsored Content component for country "
          << variations_country_code << " with ID " << *component_id_;
  RegisterSponsoredContentComponentInstaller(
      component_update_service_, *public_key_sha256,
      absl::StrFormat("Sponsored Content (%s)", variations_country_code),
      base::BindRepeating(&SponsoredContentService::LoadAndNotifyContent,
                          weak_factory_.GetWeakPtr()));

  // Sponsored content goes stale faster than the browser's default 5-hour
  // component update interval, so check more frequently than that.
  update_check_callback_ =
      base::BindRepeating(&SponsoredContentService::CheckComponentUpdate,
                          weak_factory_.GetWeakPtr(), *component_id_);

  last_update_checked_at_ = base::Time::Now();

  ScheduleNextComponentUpdateCheck();
}

void SponsoredContentService::UnregisterSponsoredContentComponent() {
  if (!component_id_) {
    return;
  }

  VLOG(6) << "Unregistering Sponsored Content component with ID "
          << *component_id_;
  observers_.Notify(&SponsoredContentServiceObserver::
                        OnSponsoredContentComponentDidUnregister);

  // `component_update_service_` is cleared by `StartTearDown` before the
  // profile manager destroys per-profile observers, so it can be null here.
  if (component_update_service_) {
    component_update_service_->UnregisterComponent(*component_id_);
  }
  component_id_.reset();

  // Drop any in-progress callbacks bound to the now-unregistered component.
  weak_factory_.InvalidateWeakPtrs();
  installed_dir_.reset();

  // Stale once unregistered; the next component's own load repopulates it.
  last_sponsored_content_.reset();
  last_sponsored_content_installed_dir_.reset();

  update_check_callback_.Reset();
  update_check_timer_.Stop();
}

void SponsoredContentService::MaybeCheckForComponentUpdate() {
  if (ShouldCheckForComponentUpdate() && update_check_callback_) {
    update_check_callback_.Run();
  }
}

void SponsoredContentService::ForceComponentUpdate() {
  if (component_id_) {
    QueueSponsoredContentComponentUpdate(*component_id_);
  }

  // Replays immediately, rather than leaving the caller with nothing. Also
  // covers override mode, which has no `component_id_` to update.
  if (installed_dir_) {
    LoadAndNotifyContent(*installed_dir_);
  }
}

void SponsoredContentService::LoadComponentFromOverridePath(
    const base::FilePath& installed_dir) {
  LoadAndNotifyContent(installed_dir);
}

void SponsoredContentService::LoadAndNotifyContent(
    const base::FilePath& installed_dir) {
  installed_dir_ = installed_dir;

  VLOG(6) << "Loading Sponsored Content from " << installed_dir;

  // The New Tab Page and sponsored sites display this content as soon as
  // it loads, so it should not wait behind lower-priority tasks.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&SponsoredContentService::MaybeReadJsonFiles,
                     installed_dir),
      base::BindOnce(
          &SponsoredContentService::HandleSponsoredContentFilesDidLoad,
          weak_factory_.GetWeakPtr(), installed_dir));
}

void SponsoredContentService::HandleSponsoredNewTabTakeoverContentCallback(
    const base::FilePath& installed_dir,
    std::optional<base::DictValue> dict) {
  observers_.Notify(&SponsoredContentServiceObserver::
                        OnSponsoredNewTabTakeoverContentDidUpdate,
                    installed_dir, dict);
}

void SponsoredContentService::HandleSponsoredSiteContentCallback(
    const base::FilePath& installed_dir,
    std::optional<base::DictValue> dict) {
  observers_.Notify(
      &SponsoredContentServiceObserver::OnSponsoredSiteContentDidUpdate,
      installed_dir, dict);
}

void SponsoredContentService::HandleSponsoredConversionConfigContentCallback(
    const base::FilePath& installed_dir,
    std::optional<base::DictValue> dict) {
  observers_.Notify(&SponsoredContentServiceObserver::
                        OnSponsoredConversionConfigContentDidUpdate,
                    installed_dir, dict);
}

void SponsoredContentService::HandleSponsoredContentFilesDidLoad(
    const base::FilePath& installed_dir,
    SponsoredContentInfo sponsored_content) {
  if (installed_dir != installed_dir_) {
    // Stale; a newer `LoadAndNotifyContent()` call already changed
    // `installed_dir_`.
    return;
  }

  // Keeps a copy so a newly added observer can be caught up later without
  // another disk read.
  last_sponsored_content_ = sponsored_content.Clone();
  last_sponsored_content_installed_dir_ = installed_dir;

  HandleSponsoredNewTabTakeoverContentCallback(
      installed_dir, std::move(sponsored_content.new_tab_takeover_dict));
  HandleSponsoredSiteContentCallback(installed_dir,
                                     std::move(sponsored_content.site_dict));
  HandleSponsoredConversionConfigContentCallback(
      installed_dir, std::move(sponsored_content.conversion_config_dict));
}

void SponsoredContentService::NotifyNewObserverOfExistingContent(
    SponsoredContentServiceObserver* const observer) {
  if (!last_sponsored_content_ ||
      last_sponsored_content_installed_dir_ != installed_dir_) {
    // Nothing has loaded yet, or a reload is in flight and the cached
    // content no longer matches the directory now being loaded.
    return;
  }

  observer->OnSponsoredNewTabTakeoverContentDidUpdate(
      *installed_dir_, last_sponsored_content_->new_tab_takeover_dict);
  observer->OnSponsoredSiteContentDidUpdate(*installed_dir_,
                                            last_sponsored_content_->site_dict);
  observer->OnSponsoredConversionConfigContentDidUpdate(
      *installed_dir_, last_sponsored_content_->conversion_config_dict);
}

///////////////////////////////////////////////////////////////////////////////

// static
std::optional<base::DictValue> SponsoredContentService::MaybeReadJsonFile(
    const base::FilePath& installed_dir,
    const std::string& json_filename) {
  const base::FilePath file_path = installed_dir.AppendASCII(json_filename);

  std::string contents;
  const bool success = base::ReadFileToString(file_path, &contents);
  if (!success || contents.empty()) {
    VLOG(6) << "Failed to read Sponsored Content JSON file " << json_filename;
    return std::nullopt;
  }

  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(contents, base::JSON_PARSE_RFC);
  if (!dict) {
    VLOG(6) << "Failed to parse Sponsored Content JSON file " << json_filename;
  }

  return dict;
}

// static
SponsoredContentInfo SponsoredContentService::MaybeReadJsonFiles(
    const base::FilePath& installed_dir) {
  SponsoredContentInfo sponsored_content;
  sponsored_content.new_tab_takeover_dict =
      MaybeReadJsonFile(installed_dir, kNewTabTakeoverJsonFilename);
  sponsored_content.site_dict =
      MaybeReadJsonFile(installed_dir, kSiteJsonFilename);
  sponsored_content.conversion_config_dict =
      MaybeReadJsonFile(installed_dir, kConversionConfigJsonFilename);
  return sponsored_content;
}

std::string SponsoredContentService::GetCountryCode() const {
  return GetVariationsCountryCode(variations_service_);
}

bool SponsoredContentService::ShouldCheckForComponentUpdate() const {
  // The component has not loaded yet.
  if (!last_update_checked_at_) {
    return false;
  }

  // The periodic check was missed, so this one is overdue.
  return base::Time::Now() - *last_update_checked_at_ >
         GetComponentUpdateCheckAfter();
}

void SponsoredContentService::ScheduleNextComponentUpdateCheck() {
  if (!update_check_callback_) {
    return;
  }

  const base::Time next_update_check_at =
      base::Time::Now() + GetComponentUpdateCheckAfter();
  update_check_timer_.Start(FROM_HERE, next_update_check_at,
                            base::BindOnce(update_check_callback_));

  if (component_id_) {
    VLOG(6) << "Scheduled update check for Sponsored Content component with "
               "ID "
            << *component_id_ << " at "
            << base::TimeFormatFriendlyDateAndTime(next_update_check_at);
  }
}

void SponsoredContentService::CheckComponentUpdate(
    const std::string& component_id) {
  last_update_checked_at_ = base::Time::Now();

  QueueSponsoredContentComponentUpdate(component_id);

  ScheduleNextComponentUpdateCheck();
}

void SponsoredContentService::OnVariationsCountryPrefChanged() {
  if (!observers_.empty()) {
    RegisterSponsoredContentComponent();
  }
}

}  // namespace sponsored_content
