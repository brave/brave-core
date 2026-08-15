/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/toolbar/brave_location_bar_model_delegate.h"

#include "base/check.h"
#include "base/feature_list.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/brave_shields/brave_shields_tab_helper.h"
#include "brave/browser/ui/brave_scheme_utils.h"
#include "brave/browser/ui/page_info/features.h"
#include "brave/components/brave_origin/buildflags/buildflags.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/constants/url_constants.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/features.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/shared_pinned_tab_service.h"
#include "brave/browser/ui/tabs/shared_pinned_tab_service_factory.h"
#endif

BraveLocationBarModelDelegate::BraveLocationBarModelDelegate() = default;

BraveLocationBarModelDelegate::~BraveLocationBarModelDelegate() = default;

// static
void BraveLocationBarModelDelegate::FormattedStringFromURL(
    const GURL& url,
    std::u16string* new_formatted_url) {
  // Replace chrome:// with brave://
  brave_utils::ReplaceChromeToBraveScheme(*new_formatted_url);
}

std::u16string
BraveLocationBarModelDelegate::FormattedStringWithEquivalentMeaning(
    const GURL& url,
    const std::u16string& formatted_url) const {
  std::u16string new_formatted_url =
      ChromeLocationBarModelDelegate::FormattedStringWithEquivalentMeaning(
          url, formatted_url);
  BraveLocationBarModelDelegate::FormattedStringFromURL(url,
                                                        &new_formatted_url);
  return new_formatted_url;
}

bool BraveLocationBarModelDelegate::GetURL(GURL* url) const {
#if !BUILDFLAG(IS_ANDROID)
  auto* active_web_contents = GetActiveWebContents();
  if (base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs) &&
      active_web_contents &&
      Profile::FromBrowserContext(active_web_contents->GetBrowserContext())
          ->GetPrefs()
          ->GetBoolean(brave_tabs::kSharedPinnedTab)) {
    content::NavigationEntry* entry = GetNavigationEntry();
    if (entry && entry->IsInitialEntry()) {
      auto* shared_pinned_tab_service =
          SharedPinnedTabServiceFactory::GetForProfile(
              Profile::FromBrowserContext(
                  active_web_contents->GetBrowserContext()));
      if (shared_pinned_tab_service &&
          shared_pinned_tab_service->IsDummyContents(active_web_contents)) {
        // Override visible url for dummy contents so that about:blank is not
        // shown in the location bar.
        // In case of new tab, we don't want it to be shown. But other
        // chrome:// scheme should be visible.
        *url = entry->GetVirtualURL().spec() == "chrome://newtab/"
                   ? GURL()
                   : entry->GetVirtualURL();
        return true;
      }
    }
  }
#endif  // !BUILDFLAG(IS_ANDROID)

  return ChromeLocationBarModelDelegate::GetURL(url);
}

const gfx::VectorIcon* BraveLocationBarModelDelegate::GetVectorIconOverride()
    const {
#if BUILDFLAG(IS_BRAVE_ORIGIN_BRANDED)
  // For Brave Origin branded builds, use the branded product icon for
  // chrome:// URLs instead of the omnibox product icon which uses the
  // regular Brave branding.
  GURL url;
  if (GetURL(&url) && url.SchemeIs(content::kChromeUIScheme)) {
    return &kLeoBraveIconOnlyFaceIcon;
  }
#endif

  // Defer to the Chromium implementation first.
  const gfx::VectorIcon* parent_icon =
      ChromeLocationBarModelDelegate::GetVectorIconOverride();
  if (parent_icon) {
    return parent_icon;
  }

  // Only override the icon if we are on a secure page.
  if (GetSecurityLevel() != security_state::SECURE) {
    return nullptr;
  }

  auto* fallback_icon = &kLeoTuneSmallIcon;

  // Return a fallback icon if the Shields/Page Info integration feature is
  // disabled.
  if (!page_info::features::IsShowBraveShieldsInPageInfoEnabled()) {
    return fallback_icon;
  }

  // Return a fallback icon if we can't determine the shields status.
  content::WebContents* web_contents = GetActiveWebContents();
  if (!web_contents) {
    return fallback_icon;
  }
  auto* shields_helper = brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  if (!shields_helper) {
    return fallback_icon;
  }

  // Return the appropriate shields icon based on the Shields status.
  auto* shields_settings = BraveShieldsSettingsServiceFactory::GetForProfile(
      Profile::FromBrowserContext(web_contents->GetBrowserContext()));
  CHECK(shields_settings);
  return shields_settings->IsBraveShieldsEnabled(
             shields_helper->GetCurrentSiteURL())
             ? &kLeoShieldDoneIcon
             : &kLeoShieldDisableFilledIcon;
}
