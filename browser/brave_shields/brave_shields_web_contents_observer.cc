/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_shields/brave_shields_web_contents_observer.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/components/brave_perf_predictor/browser/perf_predictor_tab_helper.h"
#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "brave/components/brave_user_agent/browser/brave_user_agent_exceptions.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/renderer_configuration.mojom.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "extensions/buildflags/buildflags.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/common/features.h"
#endif

#if BUILDFLAG(IS_ANDROID)
#include "brave/browser/extensions/android/brave_extension_management.h"
#include "components/embedder_support/user_agent_utils.h"
#include "extensions/common/extension_urls.h"
#else
#include "brave/browser/brave_shields/brave_shields_tab_helper.h"
#endif

using content::NavigationHandle;
using content::RenderFrameHost;
using content::WebContents;

namespace brave_shields {

namespace {

BraveShieldsWebContentsObserver* g_receiver_impl_for_testing = nullptr;

bool IsJsBlockingEnforced(content::BrowserContext* browser_context,
                          const GURL& url) {
  Profile* profile = Profile::FromBrowserContext(browser_context);
  auto* settings_service =
      BraveShieldsSettingsServiceFactory::GetForProfile(profile);
  if (!settings_service) {
    return false;
  }

  return settings_service->IsJsBlockingEnforced(url);
}

}  // namespace

BraveShieldsWebContentsObserver::~BraveShieldsWebContentsObserver() = default;

BraveShieldsWebContentsObserver::BraveShieldsWebContentsObserver(
    WebContents* web_contents)
    : WebContentsObserver(web_contents),
      content::WebContentsUserData<BraveShieldsWebContentsObserver>(
          *web_contents),
      receivers_(web_contents, this) {}

bool BraveShieldsWebContentsObserver::IsBlockedSubresource(
    const std::string& subresource) {
  return blocked_url_paths_.find(subresource) != blocked_url_paths_.end();
}

void BraveShieldsWebContentsObserver::AddBlockedSubresource(
    const std::string& subresource) {
  blocked_url_paths_.insert(subresource);
}

// static
void BraveShieldsWebContentsObserver::BindBraveShieldsHost(
    mojo::PendingAssociatedReceiver<brave_shields::mojom::BraveShieldsHost>
        receiver,
    content::RenderFrameHost* rfh) {
  if (g_receiver_impl_for_testing) {
    g_receiver_impl_for_testing->BindReceiver(std::move(receiver), rfh);
    return;
  }

  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  if (!web_contents) {
    return;
  }

  auto* shields_host =
      BraveShieldsWebContentsObserver::FromWebContents(web_contents);
  if (!shields_host) {
    return;
  }
  shields_host->BindReceiver(std::move(receiver), rfh);
}

// static
void BraveShieldsWebContentsObserver::DispatchBlockedEvent(
    const GURL& request_url,
    content::GlobalRenderFrameHostToken render_frame_token,
    const std::string& block_type) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  auto* rfh = content::RenderFrameHost::FromFrameToken(render_frame_token);
  if (!rfh) {
    return;
  }

  auto subresource = request_url.spec();
  WebContents* web_contents = WebContents::FromRenderFrameHost(rfh);
  if (rfh->IsActive()) {
    DispatchBlockedEventForWebContents(block_type, subresource, web_contents);
  }

  if (web_contents) {
    BraveShieldsWebContentsObserver* observer =
        BraveShieldsWebContentsObserver::FromWebContents(web_contents);
    if (observer && !observer->IsBlockedSubresource(subresource)) {
      observer->AddBlockedSubresource(subresource);
      PrefService* pref_service =
          Profile::FromBrowserContext(web_contents->GetBrowserContext())
              ->GetOriginalProfile()
              ->GetPrefs();

      if (block_type == kAds) {
        pref_service->SetUint64(
            prefs::kAdsBlocked,
            pref_service->GetUint64(prefs::kAdsBlocked) + 1);
      } else if (block_type == kHTTPUpgradableResources) {
        pref_service->SetUint64(
            prefs::kHttpsUpgradesStat,
            pref_service->GetUint64(prefs::kHttpsUpgradesStat) + 1);
      } else if (block_type == kJavaScript) {
        pref_service->SetUint64(
            prefs::kJavascriptBlocked,
            pref_service->GetUint64(prefs::kJavascriptBlocked) + 1);
      } else if (block_type == kFingerprintingV2) {
        pref_service->SetUint64(
            prefs::kFingerprintingBlocked,
            pref_service->GetUint64(prefs::kFingerprintingBlocked) + 1);
      }
    }
  }
  if (rfh->IsActive()) {
    brave_perf_predictor::PerfPredictorTabHelper::DispatchBlockedEvent(
        request_url.spec(), render_frame_token);
  }
}

#if !BUILDFLAG(IS_ANDROID)
// static
void BraveShieldsWebContentsObserver::DispatchBlockedEventForWebContents(
    const std::string& block_type,
    const std::string& subresource,
    WebContents* web_contents) {
  if (!web_contents) {
    return;
  }
  auto* shields_data_ctrlr = brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  // |shields_data_ctrlr| can be null if the |web_contents| is generated in
  // component layer - We don't attach any tab helpers in this case.
  if (!shields_data_ctrlr) {
    return;
  }
  shields_data_ctrlr->HandleItemBlocked(block_type, subresource);
}
// static
void BraveShieldsWebContentsObserver::DispatchAllowedOnceEventForWebContents(
    const std::string& block_type,
    const std::string& subresource,
    WebContents* web_contents) {
  if (!web_contents) {
    return;
  }
  auto* shields_data_ctrlr = brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  // |shields_data_ctrlr| can be null if the |web_contents| is generated in
  // component layer - We don't attach any tab helpers in this case.
  if (!shields_data_ctrlr) {
    return;
  }
  shields_data_ctrlr->HandleItemAllowedOnce(block_type, subresource);
}
// static
void BraveShieldsWebContentsObserver::
    DispatchWebcompatFeatureInvokedForWebContents(
        ContentSettingsType webcompat_content_settings,
        WebContents* web_contents) {
  if (!web_contents) {
    return;
  }
  auto* shields_data_ctrlr = brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  // |shields_data_ctrlr| can be null if the |web_contents| is generated in
  // component layer - We don't attach any tab helpers in this case.
  if (!shields_data_ctrlr) {
    return;
  }
  shields_data_ctrlr->HandleWebcompatFeatureInvoked(webcompat_content_settings);
}
#endif

void BraveShieldsWebContentsObserver::OnJavaScriptAllowedOnce(
    const std::u16string& details) {
#if !BUILDFLAG(IS_ANDROID)
  WebContents* web_contents =
      WebContents::FromRenderFrameHost(&receivers_.CurrentTargetFrame());
  if (!web_contents) {
    return;
  }
  DispatchAllowedOnceEventForWebContents(
      brave_shields::kJavaScript, base::UTF16ToUTF8(details), web_contents);
#endif
}

void BraveShieldsWebContentsObserver::OnWebcompatFeatureInvoked(
    ContentSettingsType webcompat_settings_type) {
#if !BUILDFLAG(IS_ANDROID)
  WebContents* web_contents =
      WebContents::FromRenderFrameHost(&receivers_.CurrentTargetFrame());
  if (!web_contents) {
    return;
  }
  DispatchWebcompatFeatureInvokedForWebContents(webcompat_settings_type,
                                                web_contents);
#endif
}

void BraveShieldsWebContentsObserver::OnJavaScriptBlocked(
    const std::u16string& details) {
  WebContents* web_contents =
      WebContents::FromRenderFrameHost(&receivers_.CurrentTargetFrame());
  if (!web_contents) {
    return;
  }
  DispatchBlockedEventForWebContents(brave_shields::kJavaScript,
                                     base::UTF16ToUTF8(details), web_contents);
}

// static
void BraveShieldsWebContentsObserver::RegisterProfilePrefs(
    PrefRegistrySimple* registry) {
  registry->RegisterUint64Pref(prefs::kAdsBlocked, 0);
  registry->RegisterUint64Pref(prefs::kTrackersBlocked, 0);
  registry->RegisterUint64Pref(prefs::kJavascriptBlocked, 0);
  registry->RegisterUint64Pref(prefs::kHttpsUpgradesStat, 0);
  registry->RegisterUint64Pref(prefs::kFingerprintingBlocked, 0);
}

void BraveShieldsWebContentsObserver::DidStartNavigation(
    NavigationHandle* navigation_handle) {
  ShieldsSettingsOrigin::OnNavigationStarted(navigation_handle);
#if BUILDFLAG(IS_ANDROID)
  if (!navigation_handle->IsInOutermostMainFrame()) {
    return;
  }
  if (!url::Origin::Create(navigation_handle->GetURL())
           .IsSameOriginWith(extension_urls::GetNewWebstoreLaunchURL()) ||
      !extensions::AreAndroidExtensionsAllowed()) {
    // Restore the tab's desktop mode override, which is only set once per
    // WebContents.
    if (ua_override_before_web_store_) {
      web_contents()->SetUserAgentOverride(*ua_override_before_web_store_,
                                           /*override_in_new_tabs=*/false);
      ua_override_before_web_store_.reset();
      ua_override_swapped_ = true;
    }
    return;
  }
  if (!ua_override_before_web_store_) {
    ua_override_before_web_store_ = web_contents()->GetUserAgentOverride();
    ua_override_swapped_ = true;
  }
  // The store only offers installs to desktop UAs. Leaving the client hints
  // metadata unset keeps the mobile viewport, unlike desktop mode.
  blink::UserAgentOverride ua_override;
  ua_override.ua_string_override =
      embedder_support::BuildUserAgentFromOSAndProduct(
          "X11; Linux x86_64", embedder_support::GetProductAndVersion());
  web_contents()->SetUserAgentOverride(ua_override,
                                       /*override_in_new_tabs=*/false);
  navigation_handle->SetIsOverridingUserAgent(true);
#endif  // BUILDFLAG(IS_ANDROID)
}

void BraveShieldsWebContentsObserver::DidFinishNavigation(
    NavigationHandle* navigation_handle) {
  ShieldsSettingsOrigin::OnNavigationFinished(navigation_handle);
#if BUILDFLAG(IS_ANDROID)
  if (!ua_override_swapped_ || !navigation_handle->IsInOutermostMainFrame() ||
      !navigation_handle->HasCommitted()) {
    return;
  }
  ua_override_swapped_ = false;
  // Content recomputes the viewport preference only when the entry's
  // overriding UA flag changes, which it doesn't between the store and a
  // desktop mode site.
  web_contents()->NotifyPreferencesChanged();
#endif  // BUILDFLAG(IS_ANDROID)
}

void BraveShieldsWebContentsObserver::DidOpenRequestedURL(
    content::WebContents* new_contents,
    content::RenderFrameHost* source_render_frame_host,
    const GURL& url,
    const content::Referrer& referrer,
    WindowOpenDisposition disposition,
    ui::PageTransition transition,
    bool started_from_context_menu,
    bool renderer_initiated) {
  ShieldsSettingsOrigin::SetForNewWindow(new_contents,
                                         source_render_frame_host);
}

void BraveShieldsWebContentsObserver::ReadyToCommitNavigation(
    NavigationHandle* navigation_handle) {
  ShieldsSettingsOrigin::OnReadyToCommitNavigation(navigation_handle);

  // Ignore same document navigations.
  if (navigation_handle->IsSameDocument()) {
    return;
  }

  // When the main frame navigates away.
  content::ReloadType reload_type = navigation_handle->GetReloadType();
  if (navigation_handle->IsInMainFrame()) {
    if (reload_type == content::ReloadType::NONE) {
      // For new loads, we reset the counters for both blocked scripts and URLs.
      allowed_scripts_.clear();
      blocked_url_paths_.clear();
    } else if (reload_type == content::ReloadType::NORMAL) {
      // For normal reloads (or loads to the current URL, internally converted
      // into reloads i.e see NavigationControllerImpl::NavigateWithoutEntry),
      // we only reset the counter for blocked URLs, not the one for scripts.
      blocked_url_paths_.clear();
    }
  }

  SendShieldsSettings(navigation_handle);
}

void BraveShieldsWebContentsObserver::BlockAllowedScripts(
    const std::vector<std::string>& scripts) {
  for (const auto& script : scripts) {
    auto origin = url::Origin::Create(GURL(script));
    bool is_origin = origin.Serialize() == script;
    std::erase_if(allowed_scripts_, [is_origin, script,
                                     origin](const std::string& value) {
      // scripts array may have both origins or full scripts paths.
      return is_origin ? url::Origin::Create(GURL(value)) == origin
                       : value == script;
    });
  }
}

void BraveShieldsWebContentsObserver::AllowScriptsOnce(
    const std::vector<std::string>& origins) {
  allowed_scripts_.insert(std::end(allowed_scripts_), std::begin(origins),
                          std::end(origins));
}

// static
void BraveShieldsWebContentsObserver::SetReceiverImplForTesting(
    BraveShieldsWebContentsObserver* impl) {
  g_receiver_impl_for_testing = impl;
}

void BraveShieldsWebContentsObserver::SendShieldsSettings(
    NavigationHandle* navigation_handle) {
  DCHECK(navigation_handle);
  RenderFrameHost* rfh = navigation_handle->GetRenderFrameHost();

  const GURL& primary_url =
      navigation_handle->GetParentFrameOrOuterDocument()
          ? navigation_handle->GetParentFrameOrOuterDocument()
                ->GetOutermostMainFrame()
                ->GetLastCommittedURL()
          : navigation_handle->GetURL();

  HostContentSettingsMap* host_content_settings_map =
      HostContentSettingsMapFactory::GetForProfile(rfh->GetBrowserContext());
  const brave_shields::mojom::FarblingLevel farbling_level =
      brave_shields::GetFarblingLevel(host_content_settings_map, primary_url);
  std::string additional_entropy;
#if BUILDFLAG(ENABLE_CONTAINERS)
  if (base::FeatureList::IsEnabled(containers::features::kContainers)) {
    additional_entropy = containers::GetContainerIdForWebContents(
        navigation_handle->GetWebContents());
  }
#endif
  auto* shields_settings_service =
      BraveShieldsSettingsServiceFactory::GetForProfile(
          Profile::FromBrowserContext(rfh->GetBrowserContext()));
  const base::Token farbling_token =
      farbling_level != brave_shields::mojom::FarblingLevel::OFF &&
              shields_settings_service
          ? shields_settings_service->GetFarblingToken(
                primary_url, base::as_byte_span(additional_entropy))
          : base::Token();
  PrefService* pref_service =
      user_prefs::UserPrefs::Get(rfh->GetBrowserContext());

  mojo::AssociatedRemote<brave_shields::mojom::BraveShields> agent;
  rfh->GetRemoteAssociatedInterfaces()->GetInterface(&agent);
  agent->SetShieldsSettings(brave_shields::mojom::ShieldsSettings::New(
      farbling_level, farbling_token, allowed_scripts_,
      brave_shields::IsReduceLanguageEnabledForProfile(pref_service),
      IsJsBlockingEnforced(rfh->GetBrowserContext(), primary_url),
      brave_user_agent::ShouldHideBraveBrand(primary_url)));
}

void BraveShieldsWebContentsObserver::BindReceiver(
    mojo::PendingAssociatedReceiver<brave_shields::mojom::BraveShieldsHost>
        receiver,
    content::RenderFrameHost* rfh) {
  receivers_.Bind(rfh, std::move(receiver));
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(BraveShieldsWebContentsObserver);

}  // namespace brave_shields
