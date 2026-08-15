/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_SHIELDS_BRAVE_SHIELDS_TAB_HELPER_H_
#define BRAVE_BROWSER_BRAVE_SHIELDS_BRAVE_SHIELDS_TAB_HELPER_H_

#include <set>
#include <string>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/scoped_observation.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/brave_shields_panel.mojom.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/favicon/core/favicon_driver_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/navigation_entry.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "url/gurl.h"

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace brave_shields {

class BraveShieldsSettingsService;

// Per-tab class to manage Shields panel data. Owned by BraveTabFeatures.
class BraveShieldsTabHelper : public tabs::ContentsObservingTabFeature,
                              public content_settings::Observer,
                              public BraveShieldsSettingsService::Observer,
                              public favicon::FaviconDriverObserver {
 public:
  DECLARE_USER_DATA(BraveShieldsTabHelper);

  static BraveShieldsTabHelper* From(tabs::TabInterface* tab);

  explicit BraveShieldsTabHelper(tabs::TabInterface& tab);
  BraveShieldsTabHelper(const BraveShieldsTabHelper&) = delete;
  BraveShieldsTabHelper& operator=(const BraveShieldsTabHelper&) = delete;
  ~BraveShieldsTabHelper() override;

  class Observer : public base::CheckedObserver {
   public:
    virtual void OnResourcesChanged() = 0;
    virtual void OnFaviconUpdated() {}
    virtual void OnShieldsEnabledChanged() {}
    virtual void OnShieldsAdBlockOnlyModeEnabledChanged() {}
    virtual void OnRepeatedReloadsDetected() {}
  };

  void HandleItemBlocked(const std::string& block_type,
                         const std::string& subresource);
  void HandleItemAllowedOnce(const std::string& allowed_once_type,
                             const std::string& subresource);
  void HandleWebcompatFeatureInvoked(
      ContentSettingsType webcompat_content_settings);
  void ClearAllResourcesList();
  int GetTotalBlockedCount();
  std::vector<GURL> GetBlockedAdsList();
  std::vector<GURL> GetHttpRedirectsList();
  std::vector<GURL> GetBlockedJsList();
  std::vector<GURL> GetAllowedJsList();
  std::vector<GURL> GetFingerprintsList();
  bool IsBraveShieldsEnabled();
  void SetBraveShieldsEnabled(bool is_enabled);
  bool IsBraveShieldsAdBlockOnlyModeEnabled();
  void SetBraveShieldsAdBlockOnlyModeEnabled(bool is_enabled);
  bool ShouldShowShieldsDisabledAdBlockOnlyModePrompt();
  void SetBraveShieldsAdBlockOnlyModePromptDismissed();
  void ReloadWebContents();
  GURL GetCurrentSiteURL() const;
  GURL GetFaviconURL(bool refresh);
  const base::flat_set<ContentSettingsType>& GetInvokedWebcompatFeatures();

  mojom::AdBlockMode GetAdBlockMode();
  mojom::FingerprintMode GetFingerprintMode();
  mojom::CookieBlockMode GetCookieBlockMode();
  mojom::HttpsUpgradeMode GetHttpsUpgradeMode();
  bool GetNoScriptEnabled();
  void SetAdBlockMode(mojom::AdBlockMode mode);
  void SetCookieBlockMode(mojom::CookieBlockMode mode);
  void SetHttpsUpgradeMode(mojom::HttpsUpgradeMode mode);
  void SetIsNoScriptEnabled(bool is_enabled);
  void AllowScriptsOnce(const std::vector<std::string>& origins);
  void BlockAllowedScripts(const std::vector<std::string>& origins);
  void SetWebcompatEnabled(ContentSettingsType webcompat_settings_type,
                           bool enabled);
  base::flat_map<ContentSettingsType, bool> GetWebcompatSettings();
  bool GetAllowElementBlockerInPrivateModeEnabled();

  void AddObserver(Observer* obs);
  void RemoveObserver(Observer* obs);
  bool HasObserver(Observer* observer);

  base::WeakPtr<BraveShieldsTabHelper> GetWeakPtr();

 private:
  struct RepeatedReloadsCounter {
    base::Time initial_reload_at;
    size_t reloads_count = 0;
  };

  // content::WebContentsObserver
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;

  // tabs::ContentsObservingTabFeature
  void OnDiscardContents(tabs::TabInterface* tab,
                         content::WebContents* old_contents,
                         content::WebContents* new_contents) override;

  // content_settings::Observer
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  // BraveShieldsSettingsService::Observer
  void OnShieldsSettingsChanged(const std::string& etld_plus_one) override;

  // favicon::FaviconDriverObserver
  void OnFaviconUpdated(favicon::FaviconDriver* favicon_driver,
                        NotificationIconType notification_icon_type,
                        const GURL& icon_url,
                        bool icon_url_changed,
                        const gfx::Image& image) override;

  void MaybeNotifyRepeatedReloads(content::NavigationHandle* navigation_handle);

  void OnShieldsAdBlockOnlyModeEnabledChanged();

  bool navigation_triggered_by_shields_changes_ = false;
  std::optional<RepeatedReloadsCounter> repeated_reloads_counter_;

  base::ObserverList<Observer> observer_list_;
  std::set<GURL> resource_list_blocked_ads_;
  std::set<GURL> resource_list_http_redirects_;
  std::set<GURL> resource_list_blocked_js_;
  std::set<GURL> resource_list_allowed_once_js_;
  std::set<GURL> resource_list_blocked_fingerprints_;
  base::flat_set<ContentSettingsType> webcompat_features_invoked_;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      observation_{this};
  const raw_ref<HostContentSettingsMap> host_content_settings_map_;
  const raw_ref<BraveShieldsSettingsService> brave_shields_settings_;
  base::ScopedObservation<BraveShieldsSettingsService,
                          BraveShieldsSettingsService::Observer>
      brave_shields_settings_observation_{this};

  PrefChangeRegistrar local_state_change_registrar_;

  ui::ScopedUnownedUserData<BraveShieldsTabHelper> scoped_unowned_user_data_;

  base::WeakPtrFactory<BraveShieldsTabHelper> weak_factory_{this};
};

}  // namespace brave_shields

#endif  // BRAVE_BROWSER_BRAVE_SHIELDS_BRAVE_SHIELDS_TAB_HELPER_H_
