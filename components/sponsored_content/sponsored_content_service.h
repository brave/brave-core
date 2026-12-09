/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_SERVICE_H_
#define BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_SERVICE_H_

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/time/time.h"
#include "base/timer/wall_clock_timer.h"
#include "brave/components/sponsored_content/sponsored_content_info.h"
#include "brave/components/sponsored_content/sponsored_content_service_observer.h"
#include "components/prefs/pref_change_registrar.h"

namespace base {
class DictValue;
}  // namespace base

namespace component_updater {
class ComponentUpdateService;
}  // namespace component_updater

class PrefService;

namespace variations {
class VariationsService;
}  // namespace variations

namespace sponsored_content {

// Delivers sponsored content via Component Updater; the component stays
// registered as long as any observer has been added.
class SponsoredContentService {
 public:
  SponsoredContentService(
      variations::VariationsService* variations_service,
      component_updater::ComponentUpdateService* component_update_service);

  // Also re-registers the component when `local_state`'s country changes
  // while any observer is added.
  SponsoredContentService(
      variations::VariationsService* variations_service,
      component_updater::ComponentUpdateService* component_update_service,
      PrefService& local_state);

  SponsoredContentService(const SponsoredContentService&) = delete;
  SponsoredContentService& operator=(const SponsoredContentService&) = delete;

  virtual ~SponsoredContentService();

  // Clears the pointers to objects this class does not own, ahead of the
  // destructor, before `BrowserProcessImpl::StartTearDown()` destroys them.
  void StartTearDown();

  // Adding an already-added observer replays current sponsored content
  // instead of `DCHECK`ing, so this is safe to call unconditionally.
  void AddObserver(SponsoredContentServiceObserver* observer);

  // Skips Component Updater registration, for paths that load content via
  // `LoadComponentFromOverridePath()`. Safe to call again for `observer`.
  void AddObserverForOverridePath(SponsoredContentServiceObserver* observer);

  // Unregisters the component once the last observer is removed.
  void RemoveObserver(SponsoredContentServiceObserver* observer);

  // Returns `std::nullopt` before the component is registered, or once
  // unregistered.
  const std::optional<std::string>& GetComponentId() const;

  // Re-registers for a reason other than an observer's interest, e.g. a
  // country change.
  virtual void RegisterSponsoredContentComponent();

  // A no-op if no component is currently registered.
  virtual void UnregisterSponsoredContentComponent();

  // Runs the pending update check callback only if one is due.
  void MaybeCheckForComponentUpdate();

  // Queues a check on the existing installation rather than re-registering,
  // which would race Component Updater's own cleanup.
  void ForceComponentUpdate();

  // Loads sponsored content from `installed_dir` for dev-only path-override
  // switches. A concurrent real registration's unregister can drop this too.
  virtual void LoadComponentFromOverridePath(
      const base::FilePath& installed_dir);

 protected:
  virtual void LoadAndNotifyContent(const base::FilePath& installed_dir);

  void HandleSponsoredNewTabTakeoverContentCallback(
      const base::FilePath& installed_dir,
      std::optional<base::DictValue> dict);
  void HandleSponsoredSiteContentCallback(const base::FilePath& installed_dir,
                                          std::optional<base::DictValue> dict);
  void HandleSponsoredConversionConfigContentCallback(
      const base::FilePath& installed_dir,
      std::optional<base::DictValue> dict);

  void SetInstalledDirForTesting(const base::FilePath& installed_dir) {
    installed_dir_ = installed_dir;
  }

  // Drops the result if a newer `LoadAndNotifyContent()` call already
  // updated `installed_dir_`, so stale content never overwrites fresh.
  void HandleSponsoredContentFilesDidLoad(
      const base::FilePath& installed_dir,
      SponsoredContentInfo sponsored_content);

 private:
  // Delivers the last-loaded content to `observer` only, rather than
  // `LoadAndNotifyContent`'s broadcast to every observer.
  void NotifyNewObserverOfExistingContent(
      SponsoredContentServiceObserver* observer);

  static std::optional<base::DictValue> MaybeReadJsonFile(
      const base::FilePath& installed_dir,
      const std::string& json_filename);

  // Reads all of the sponsored content component's JSON files. Runs on the
  // `ThreadPool`.
  static SponsoredContentInfo MaybeReadJsonFiles(
      const base::FilePath& installed_dir);

  virtual std::string GetCountryCode() const;

  bool ShouldCheckForComponentUpdate() const;

  void ScheduleNextComponentUpdateCheck();
  void CheckComponentUpdate(const std::string& component_id);

  // Re-registers the component for the new country.
  void OnVariationsCountryPrefChanged();

  std::optional<base::Time> last_update_checked_at_;

  base::WallClockTimer update_check_timer_;
  base::RepeatingClosure update_check_callback_;

  std::optional<std::string> component_id_;
  std::optional<base::FilePath> installed_dir_;

  // Lets a newly added observer catch up without a second disk read. Paired
  // with the directory it was read for, so a reload in flight is not
  // replayed against the directory it is loading into.
  std::optional<SponsoredContentInfo> last_sponsored_content_;
  std::optional<base::FilePath> last_sponsored_content_installed_dir_;

  base::ObserverList<SponsoredContentServiceObserver> observers_;

  // Watches `local_state`'s country pref so the component re-registers when
  // it changes while any observer is added.
  PrefChangeRegistrar pref_change_registrar_;

  // `variations_service` can be null in test. Cleared by `StartTearDown`,
  // since `BrowserProcessImpl::StartTearDown()` destroys the real one.
  raw_ptr<variations::VariationsService> variations_service_;  // Not owned.

  raw_ptr<component_updater::ComponentUpdateService>
      component_update_service_;  // Not owned.

  base::WeakPtrFactory<SponsoredContentService> weak_factory_{this};
};

}  // namespace sponsored_content

#endif  // BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_SERVICE_H_
