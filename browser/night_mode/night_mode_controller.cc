// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/night_mode/night_mode_controller.h"

#include "brave/browser/night_mode/night_mode_utils.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"

namespace night_mode {

DEFINE_USER_DATA(NightModeController);

// static
std::unique_ptr<NightModeController> NightModeController::MaybeCreate(
    tabs::TabInterface& tab) {
  if (!IsSupportedForProfile(*Profile::FromBrowserContext(
          tab.GetContents()->GetBrowserContext()))) {
    return nullptr;
  }
  return std::make_unique<NightModeController>(tab);
}

// static
NightModeController* NightModeController::FromWebContents(
    content::WebContents* web_contents) {
  tabs::TabInterface* tab =
      tabs::TabInterface::MaybeGetFromContents(web_contents);
  return tab ? Get(tab->GetUnownedUserDataHost()) : nullptr;
}

NightModeController::NightModeController(tabs::TabInterface& tab)
    : tabs::ContentsObservingTabFeature(tab),
      scoped_unowned_user_data_(tab.GetUnownedUserDataHost(), *this) {
  if (auto* map = HostContentSettingsMapFactory::GetForProfile(
          tab.GetContents()->GetBrowserContext())) {
    observation_.Observe(map);
  }
}

NightModeController::~NightModeController() = default;

const NightModeController::Page* NightModeController::committing_page() const {
  return committing_navigation_ ? &committing_navigation_->page : nullptr;
}

void NightModeController::OnDiscardContents(
    tabs::TabInterface* tab,
    content::WebContents* old_contents,
    content::WebContents* new_contents) {
  tabs::ContentsObservingTabFeature::OnDiscardContents(tab, old_contents,
                                                       new_contents);
  committing_navigation_.reset();
}

void NightModeController::ReadyToCommitNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInPrimaryMainFrame() ||
      navigation_handle->IsSameDocument()) {
    return;
  }
  Page page{.url = navigation_handle->GetURL(),
            .is_webui = navigation_handle->GetRenderFrameHost()
                            ->GetSiteInstance()
                            ->GetSecurityPrincipal()
                            .IsWebUI()};
  const bool darken = ShouldDarkenPage(
      *Profile::FromBrowserContext(web_contents()->GetBrowserContext()),
      page.url, page.is_webui);
  committing_navigation_ = CommittingNavigation{
      .navigation_id = navigation_handle->GetNavigationId(),
      .page = std::move(page)};
  // Sent now, the updated WebPreferences reach the renderer before the commit.
  if (darken !=
      web_contents()->GetOrCreateWebPreferences().force_dark_mode_enabled) {
    web_contents()->OnWebPreferencesChanged();
  }
}

void NightModeController::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  // Once the navigation finishes, the last committed page applies again.
  if (committing_navigation_ && committing_navigation_->navigation_id ==
                                    navigation_handle->GetNavigationId()) {
    committing_navigation_.reset();
  }
}

void NightModeController::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (!web_contents() ||
      !content_type_set.Contains(ContentSettingsType::AUTO_DARK_WEB_CONTENT)) {
    return;
  }
  const GURL& url = committing_navigation_
                        ? committing_navigation_->page.url
                        : web_contents()->GetLastCommittedURL();
  if (primary_pattern.Matches(url)) {
    web_contents()->OnWebPreferencesChanged();
  }
}

}  // namespace night_mode
