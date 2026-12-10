/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/public/pinned_tab_reset_utils.h"

#include <string>
#include <string_view>

#include "base/containers/map_util.h"
#include "base/feature_list.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "brave/browser/sessions/brave_session_keys.h"
#include "brave/browser/ui/tabs/public/pinned_tab_reset_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/features.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/events/event.h"
#include "url/url_constants.h"

namespace {

// The URL the tab was pinned with, stored in a PinnedTabCodec entry of the
// startup pinned tabs pref. Kept apart from upstream's "url", the last
// visited page, so turning the pinned tab reset feature off restores that
// instead. Distinct from kBravePinnedTabUrlKey, the SessionTab::extra_data
// key used for the close-tab/session-restore path.
constexpr char kBravePinnedUrl[] = "brave_pinned_url";

void PersistPinnedUrl(content::WebContents* contents,
                      const std::string& value) {
  auto* helper = sessions::SessionTabHelper::FromWebContents(contents);
  if (!helper || !helper->window_id().is_valid()) {
    return;
  }
  auto* session_service = SessionServiceFactory::GetForProfileIfExisting(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  if (!session_service) {
    return;
  }
  session_service->AddTabExtraData(helper->window_id(), helper->session_id(),
                                   kBravePinnedTabUrlKey, value);
}

// Marks contents that must never get a pinned URL: either because they only
// stand in for other contents, like a shared pinned tab placeholder, or
// because they're simply excluded with no stand-in, like the sidebar web
// panel's tab.
class PinnedTabResetExcludedData
    : public content::WebContentsUserData<PinnedTabResetExcludedData> {
 public:
  PinnedTabResetExcludedData(const PinnedTabResetExcludedData&) = delete;
  PinnedTabResetExcludedData& operator=(const PinnedTabResetExcludedData&) =
      delete;
  ~PinnedTabResetExcludedData() override = default;

  content::WebContents* stands_in_for() const { return stands_in_for_.get(); }

 private:
  friend WebContentsUserData;
  WEB_CONTENTS_USER_DATA_KEY_DECL();

  PinnedTabResetExcludedData(content::WebContents* contents,
                             content::WebContents* stands_in_for)
      : content::WebContentsUserData<PinnedTabResetExcludedData>(*contents),
        stands_in_for_(stands_in_for ? stands_in_for->GetWeakPtr() : nullptr) {}

  base::WeakPtr<content::WebContents> stands_in_for_;
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PinnedTabResetExcludedData);

// Holds the URL a pinned tab was pinned with. Attached to the WebContents so it
// follows the tab when it moves between windows.
class PinnedTabUrlData : public content::WebContentsUserData<PinnedTabUrlData>,
                         public content::WebContentsObserver {
 public:
  PinnedTabUrlData(const PinnedTabUrlData&) = delete;
  PinnedTabUrlData& operator=(const PinnedTabUrlData&) = delete;
  ~PinnedTabUrlData() override = default;

  static void Set(content::WebContents* contents, const GURL& url) {
    if (pinned_tab_reset::IsExcluded(contents)) {
      return;
    }
    PinnedTabUrlData::CreateForWebContents(contents);
    auto* data = PinnedTabUrlData::FromWebContents(contents);
    data->url_ = url;
    data->awaiting_first_commit_ = false;
    PersistPinnedUrl(contents, url.spec());
  }

  // For a tab that is pinned before it has a URL, e.g. one opened on startup:
  // the first committed URL is the one it was pinned with.
  static void AwaitFirstCommit(content::WebContents* contents) {
    if (pinned_tab_reset::IsExcluded(contents)) {
      return;
    }
    PinnedTabUrlData::CreateForWebContents(contents);
    PinnedTabUrlData::FromWebContents(contents)->awaiting_first_commit_ = true;
  }

  static void Clear(content::WebContents* contents) {
    if (!PinnedTabUrlData::FromWebContents(contents)) {
      return;
    }
    contents->SetUserData(PinnedTabUrlData::UserDataKey(), {});
    PersistPinnedUrl(contents, std::string());
  }

  const GURL& url() const { return url_; }

 private:
  friend WebContentsUserData;
  WEB_CONTENTS_USER_DATA_KEY_DECL();

  explicit PinnedTabUrlData(content::WebContents* contents)
      : content::WebContentsUserData<PinnedTabUrlData>(*contents),
        content::WebContentsObserver(contents) {}

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (!awaiting_first_commit_ || !handle->IsInPrimaryMainFrame() ||
        !handle->HasCommitted() || handle->IsErrorPage() ||
        handle->IsSameDocument() ||
        !pinned_tab_reset::IsUsablePinnedUrl(handle->GetURL())) {
      return;
    }
    Set(web_contents(), handle->GetURL());
  }

  GURL url_;
  bool awaiting_first_commit_ = false;
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PinnedTabUrlData);

}  // namespace

namespace pinned_tab_reset {

std::optional<GURL> GetPinnedUrl(const content::WebContents* contents) {
  if (!base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    return std::nullopt;
  }
  const auto* data = PinnedTabUrlData::FromWebContents(contents);
  if (!data || IsExcluded(contents) || !IsUsablePinnedUrl(data->url())) {
    return std::nullopt;
  }
  return data->url();
}

void ExcludeFromPinnedTabReset(content::WebContents* contents,
                               content::WebContents* stands_in_for) {
  PinnedTabResetExcludedData::CreateForWebContents(contents, stands_in_for);
}

void MaybeEncodePinnedUrl(const content::WebContents* contents,
                          base::Value& value) {
  if (const auto url = GetPinnedUrl(contents)) {
    value.GetDict().Set(kBravePinnedUrl, url->spec());
  }
}

std::optional<GURL> MaybeDecodePinnedUrl(const base::Value& value) {
  if (!base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    return std::nullopt;
  }
  const std::optional<std::string_view> spec =
      value.GetDict().FindStr(kBravePinnedUrl);
  if (!spec) {
    return std::nullopt;
  }
  const GURL url(*spec);
  return IsUsablePinnedUrl(url) ? std::make_optional(url) : std::nullopt;
}

bool IsUsablePinnedUrl(const GURL& url) {
  return url.is_valid() && !url.is_empty() && !url.IsAboutBlank() &&
         !url.SchemeIs(url::kJavaScriptScheme);
}

bool IsExcluded(const content::WebContents* contents) {
  return !!PinnedTabResetExcludedData::FromWebContents(contents);
}

bool IsExcludedWithoutStandIn(const content::WebContents* contents) {
  const auto* excluded = PinnedTabResetExcludedData::FromWebContents(contents);
  return excluded && !excluded->stands_in_for();
}

content::WebContents* GetContentsWithPinnedUrl(content::WebContents* contents) {
  if (const auto* excluded =
          PinnedTabResetExcludedData::FromWebContents(contents)) {
    contents = excluded->stands_in_for();
  }
  return contents && GetPinnedUrl(contents) ? contents : nullptr;
}

bool HasRecordedPinnedUrl(const content::WebContents* contents) {
  return !!PinnedTabUrlData::FromWebContents(contents);
}

void RecordPinnedUrl(content::WebContents* contents) {
  if (IsExcluded(contents)) {
    return;
  }
  // A pending URL may never commit, so a tab without a committed page waits
  // for its first one.
  const GURL& url = contents->GetLastCommittedURL();
  if (IsUsablePinnedUrl(url)) {
    SetPinnedUrl(contents, url);
  } else {
    PinnedTabUrlData::AwaitFirstCommit(contents);
  }
}

void SetPinnedUrl(content::WebContents* contents, const GURL& url) {
  PinnedTabUrlData::Set(contents, url);
}

void ClearPinnedUrl(content::WebContents* contents) {
  PinnedTabUrlData::Clear(contents);
}

void MaybeResetOnMousePressed(tabs::TabInterface* tab,
                              const ui::MouseEvent& event) {
  if (!tab || !tab->IsPinned()) {
    return;
  }

  constexpr int kModifierMask = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                                ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN;
  if (!event.IsOnlyLeftMouseButton() || event.GetClickCount() != 2 ||
      (event.flags() & kModifierMask)) {
    return;
  }

  if (auto* controller =
          PinnedTabResetController::From(tab->GetBrowserWindowInterface())) {
    controller->ResetPinnedTab(tab);
  }
}

void MaybePopulateExtraData(BrowserWindowInterface& browser,
                            int index,
                            std::map<std::string, std::string>& extra_data) {
  if (auto* controller = PinnedTabResetController::From(&browser)) {
    controller->PopulateExtraData(index, extra_data);
  }
}

void MaybeRestoreFromExtraData(
    BrowserWindowInterface* browser,
    content::WebContents* restored_contents,
    const std::map<std::string, std::string>& extra_data) {
  auto* controller = PinnedTabResetController::From(browser);
  if (!controller || !restored_contents) {
    return;
  }
  if (const std::string* url =
          base::FindOrNull(extra_data, kBravePinnedTabUrlKey)) {
    controller->RestorePinnedUrl(restored_contents, GURL(*url));
  }
}

}  // namespace pinned_tab_reset
