// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_CONTROLLER_H_
#define BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_CONTROLLER_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "base/scoped_observation.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "url/gurl.h"

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace night_mode {

// Keeps the tab's WebPreferences in sync with Night Mode, so its page is
// darkened or restored without a reload:
// - When an exclusion that matches the page changes.
// - When a navigation is about to commit a page that Night Mode treats
//   differently from the current one. Otherwise the new page would start with
//   the previous page's state until the navigation finishes.
// Owned by BraveTabFeatures.
class NightModeController : public tabs::ContentsObservingTabFeature,
                            public content_settings::Observer {
 public:
  DECLARE_USER_DATA(NightModeController);

  // The page in the tab's main frame that WebPreferences apply to.
  struct Page {
    GURL url;
    bool is_webui = false;
  };

  // Returns null in windows where Night Mode doesn't apply, i.e. Tor windows.
  static std::unique_ptr<NightModeController> MaybeCreate(
      tabs::TabInterface& tab);

  // Returns the controller of the tab showing `web_contents`, or null.
  static NightModeController* FromWebContents(
      content::WebContents* web_contents);

  explicit NightModeController(tabs::TabInterface& tab);
  NightModeController(const NightModeController&) = delete;
  NightModeController& operator=(const NightModeController&) = delete;
  ~NightModeController() override;

  // The page that a main frame navigation is about to commit, or null.
  // WebPreferences computed meanwhile should apply to it rather than to the
  // last committed page.
  const Page* committing_page() const;

 private:
  struct CommittingNavigation {
    int64_t navigation_id = 0;
    Page page;
  };

  // tabs::ContentsObservingTabFeature:
  void OnDiscardContents(tabs::TabInterface* tab,
                         content::WebContents* old_contents,
                         content::WebContents* new_contents) override;

  // content::WebContentsObserver:
  void ReadyToCommitNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  std::optional<CommittingNavigation> committing_navigation_;

  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      observation_{this};

  ui::ScopedUnownedUserData<NightModeController> scoped_unowned_user_data_;
};

}  // namespace night_mode

#endif  // BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_CONTROLLER_H_
