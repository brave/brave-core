/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/extensions/android/web_store_desktop_mode_tab_helper.h"

#include <string_view>

#include "base/functional/callback_helpers.h"
#include "base/strings/strcat.h"
#include "brave/browser/extensions/android/brave_extension_management.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "extensions/common/extension_urls.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace extensions {

namespace {

// Also matches http and the legacy store: typed URLs start as http, and both
// reach the store through a redirect, which is too late to request desktop
// mode.
bool IsWebStoreUrl(const GURL& url) {
  GURL https_url = url;
  if (url.SchemeIs(url::kHttpScheme)) {
    GURL::Replacements replacements;
    replacements.SetSchemeStr(url::kHttpsScheme);
    https_url = url.ReplaceComponents(replacements);
  }
  const url::Origin origin = url::Origin::Create(https_url);
  if (origin.IsSameOriginWith(extension_urls::GetNewWebstoreLaunchURL())) {
    return true;
  }
  // The legacy host also serves unrelated pages.
  const GURL legacy_url = extension_urls::GetWebstoreLaunchURL();
  const std::string_view path = https_url.path();
  return origin.IsSameOriginWith(legacy_url) &&
         (path == legacy_url.path() ||
          path.starts_with(base::StrCat({legacy_url.path(), "/"})));
}

// Android counterpart of brave_extension's webstore.ts. The store renders the
// buttons as it loads, so this relabels both now and on later mutations. Only
// the product name is replaced, as it isn't translated.
constexpr char16_t kRelabelButtonsScript[] =
    uR"js((() => {
  const relabel = () => {
    for (const button of document.querySelectorAll(
        'div.webstore-test-button-label, button span[jsname]:not(:empty)')) {
      if (button.textContent.includes('Chrome')) {
        button.textContent = button.textContent.replace('Chrome', 'Brave')
      }
    }
  }
  relabel()
  new MutationObserver(relabel).observe(
      document, {attributes: true, childList: true, subtree: true})
})())js";

}  // namespace

// static
std::unique_ptr<WebStoreDesktopModeTabHelper>
WebStoreDesktopModeTabHelper::MaybeCreate(tabs::TabInterface& tab) {
  if (!AreAndroidExtensionsAllowed()) {
    return nullptr;
  }
  return std::make_unique<WebStoreDesktopModeTabHelper>(tab);
}

WebStoreDesktopModeTabHelper::WebStoreDesktopModeTabHelper(
    tabs::TabInterface& tab)
    : tabs::ContentsObservingTabFeature(tab) {}

WebStoreDesktopModeTabHelper::~WebStoreDesktopModeTabHelper() = default;

void WebStoreDesktopModeTabHelper::DidStartNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInOutermostMainFrame() ||
      !IsWebStoreUrl(navigation_handle->GetURL())) {
    return;
  }
  // Chrome's RequestDesktopSiteWebContentsObserverAndroid also sets this flag
  // for renderer-initiated navigations. That observer is added before this
  // one, so the value set here wins.
  navigation_handle->SetIsOverridingUserAgent(true);
}

void WebStoreDesktopModeTabHelper::PrimaryMainDocumentElementAvailable() {
  content::RenderFrameHost* rfh = web_contents()->GetPrimaryMainFrame();
  if (!IsWebStoreUrl(rfh->GetLastCommittedURL())) {
    return;
  }
  rfh->ExecuteJavaScriptInIsolatedWorld(kRelabelButtonsScript,
                                        base::DoNothing(),
                                        ISOLATED_WORLD_ID_BRAVE_INTERNAL);
}

bool UpdateViewportMetaForWebStore(content::WebContents* web_contents,
                                   blink::web_pref::WebPreferences* prefs) {
  bool value;
  if (AreAndroidExtensionsAllowed() &&
      IsWebStoreUrl(
          web_contents->GetPrimaryMainFrame()->GetLastCommittedURL())) {
    value = true;
  } else {
    // Same as WebContentsImpl::ComputeWebPreferences on Android.
    content::NavigationEntry* entry =
        web_contents->GetController().GetVisibleEntry();
    const blink::UserAgentOverride ua_override =
        web_contents->GetUserAgentOverride();
    value = !(entry && entry->GetIsOverridingUserAgent() &&
              ua_override.ua_metadata_override &&
              !ua_override.ua_metadata_override->mobile);
  }
  const bool changed = prefs->viewport_meta_enabled != value;
  prefs->viewport_meta_enabled = value;
  return changed;
}

}  // namespace extensions
