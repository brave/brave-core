/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/public/pinned_tab_reset_utils.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/containers/map_util.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/values.h"
#include "brave/browser/sessions/brave_session_keys.h"
#include "brave/browser/ui/tabs/public/pinned_tab_reset_controller.h"
#include "brave/browser/ui/tabs/public/shared_pinned_tab_utils.h"
#include "brave/browser/ui/tabs/public/web_panel_marker.h"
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

// Runs `callback` with the first recordable URL `contents` commit. An error
// page counts, as it commits the URL that failed to load.
class FirstCommitWaiter : public content::WebContentsObserver {
 public:
  using Callback = base::OnceCallback<void(const GURL&)>;

  FirstCommitWaiter(content::WebContents* contents, Callback callback)
      : content::WebContentsObserver(contents),
        callback_(std::move(callback)) {}
  FirstCommitWaiter(const FirstCommitWaiter&) = delete;
  FirstCommitWaiter& operator=(const FirstCommitWaiter&) = delete;
  ~FirstCommitWaiter() override = default;

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
        handle->IsSameDocument() ||
        !pinned_tab_reset::IsRecordableUrl(handle->GetURL())) {
      return;
    }
    // May destroy `this`.
    std::move(callback_).Run(handle->GetURL());
  }

 private:
  Callback callback_;
};

// Holds the URL a pinned tab was pinned with. Attached to the WebContents, not
// to the tab, so that it follows a shared pinned tab's contents as they move
// between the tabs that stand in for them in other windows.
class PinnedTabUrlData : public content::WebContentsUserData<PinnedTabUrlData> {
 public:
  PinnedTabUrlData(const PinnedTabUrlData&) = delete;
  PinnedTabUrlData& operator=(const PinnedTabUrlData&) = delete;
  ~PinnedTabUrlData() override = default;

  static void Set(content::WebContents* contents, const GURL& url) {
    // E.g. dummy contents replacing shared contents that moved to another
    // window, or contents that became dummy contents while waiting.
    if (pinned_tab_reset::IsExcluded(contents)) {
      return;
    }
    auto* data = PinnedTabUrlData::GetOrCreateForWebContents(contents);
    data->url_ = url;
    data->first_commit_waiter_.reset();
    PersistPinnedUrl(contents, url.spec());
  }

  // For a tab that is pinned before it has a URL, e.g. one opened on startup:
  // the first committed URL is the one it was pinned with, so a later
  // navigation doesn't become the pinned URL instead.
  static void AwaitFirstCommit(content::WebContents* contents) {
    CHECK(!pinned_tab_reset::IsExcluded(contents));
    PinnedTabUrlData::GetOrCreateForWebContents(contents)
        ->first_commit_waiter_ = std::make_unique<FirstCommitWaiter>(
        contents,
        base::BindOnce(&PinnedTabUrlData::Set, base::Unretained(contents)));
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
      : content::WebContentsUserData<PinnedTabUrlData>(*contents) {}

  GURL url_;
  std::unique_ptr<FirstCommitWaiter> first_commit_waiter_;
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PinnedTabUrlData);

}  // namespace

namespace pinned_tab_reset {

std::optional<GURL> GetPinnedUrl(const content::WebContents* contents) {
  if (!base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    return std::nullopt;
  }
  const auto* data = PinnedTabUrlData::FromWebContents(contents);
  if (!data || IsExcluded(contents) || !IsRecordableUrl(data->url())) {
    return std::nullopt;
  }
  return data->url();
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
  const GURL url(
      value.GetDict().FindStr(kBravePinnedUrl).value_or(std::string_view()));
  return IsRecordableUrl(url) ? std::make_optional(url) : std::nullopt;
}

bool IsRecordableUrl(const GURL& url) {
  return url.is_valid() && !url.is_empty() && !url.IsAboutBlank() &&
         !url.SchemeIs(url::kJavaScriptScheme);
}

bool IsExcluded(const content::WebContents* contents) {
  return WebPanelMarker::FromWebContents(contents) ||
         IsDummyContentsOfSharedContents(contents);
}

bool IsDummyContentsOfSharedContents(const content::WebContents* contents) {
  return !!brave_tabs::GetSharedContentsForDummyContents(contents);
}

content::WebContents* GetContentsWithPinnedUrl(content::WebContents* contents) {
  if (auto* shared = brave_tabs::GetSharedContentsForDummyContents(contents)) {
    contents = shared;
  } else if (WebPanelMarker::FromWebContents(contents)) {
    return nullptr;
  }
  return GetPinnedUrl(contents) ? contents : nullptr;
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
  if (IsRecordableUrl(url)) {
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

bool MaybeResetOnMousePressed(tabs::TabInterface* tab,
                              const ui::MouseEvent& event) {
  if (!tab || !tab->IsPinned() || !tab->IsActivated()) {
    return false;
  }

  constexpr int kModifierMask = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                                ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN;
  if (!event.IsOnlyLeftMouseButton() || event.GetClickCount() != 2 ||
      (event.flags() & kModifierMask)) {
    return false;
  }

  auto* controller =
      PinnedTabResetController::From(tab->GetBrowserWindowInterface());
  return controller && controller->ResetPinnedTab(tab);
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
  if (const std::string* url =
          base::FindOrNull(extra_data, kBravePinnedTabUrlKey)) {
    MaybeRestorePinnedUrl(browser, restored_contents, GURL(*url));
  }
}

void MaybeRestorePinnedUrl(BrowserWindowInterface* browser,
                           content::WebContents* contents,
                           const GURL& url) {
  auto* controller = PinnedTabResetController::From(browser);
  if (!controller || !contents) {
    return;
  }
  controller->RestorePinnedUrl(contents, url);
}

}  // namespace pinned_tab_reset
