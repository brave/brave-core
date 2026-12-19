/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_rewards/rewards_page_ui.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "brave/browser/brave_adaptive_captcha/brave_adaptive_captcha_service_factory.h"
#include "brave/browser/brave_rewards/rewards_service_factory.h"
#include "brave/browser/ui/webui/brave_rewards/rewards_page_data_source.h"
#include "brave/browser/ui/webui/brave_rewards/rewards_page_handler.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"

#if BUILDFLAG(IS_ANDROID)
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "ui/base/base_window.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/browser/brave_ads/ads_service_factory.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

using brave_adaptive_captcha::BraveAdaptiveCaptchaServiceFactory;

namespace brave_rewards {

namespace {

#if BUILDFLAG(IS_ANDROID)

class AndroidBubbleDelegate : public RewardsPageHandler::BubbleDelegate {
 public:
  explicit AndroidBubbleDelegate(Profile& profile) : profile_(profile) {}
  ~AndroidBubbleDelegate() override = default;

  void ShowUI() override {}

  void OpenTab(const std::string& url) override {
    GURL target_url(url);
    if (!target_url.is_valid()) {
      return;
    }
    // The Rewards page runs in a Custom Tab, so open the link in the tabbed
    // browser and bring that to the front. Navigate() creates a browser window
    // if there isn't one, which it only does asynchronously on Android.
    auto params = std::make_unique<NavigateParams>(&profile_.get(), target_url,
                                                   ui::PAGE_TRANSITION_LINK);
    params->disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
    NavigateParams* params_ptr = params.get();
    Navigate(params_ptr,
             base::BindOnce(
                 [](std::unique_ptr<NavigateParams> params,
                    base::WeakPtr<content::NavigationHandle> handle) {
                   if (!handle) {
                     return;
                   }
                   tabs::TabInterface* tab =
                       tabs::TabInterface::MaybeGetFromContents(
                           handle->GetWebContents());
                   BrowserWindowInterface* browser =
                       tab ? tab->GetBrowserWindowInterface() : nullptr;
                   if (browser) {
                     browser->GetWindow()->Activate();
                   }
                 },
                 std::move(params)));
  }

  std::string GetPublisherIdForActiveTab() override { return ""; }

 private:
  const raw_ref<Profile> profile_;
};

std::unique_ptr<RewardsPageHandler::BubbleDelegate> MakeBubbleDelegate(
    Profile& profile) {
  return std::make_unique<AndroidBubbleDelegate>(profile);
}

#else

std::unique_ptr<RewardsPageHandler::BubbleDelegate> MakeBubbleDelegate(
    Profile&) {
  return nullptr;
}

#endif  // BUILDFLAG(IS_ANDROID)

}  // namespace

RewardsPageUI::RewardsPageUI(content::WebUI* web_ui, std::string_view host)
    : WebUIController(web_ui) {
  CreateAndAddRewardsPageDataSource(*web_ui, host);
}

RewardsPageUI::~RewardsPageUI() = default;

void RewardsPageUI::BindInterface(
    mojo::PendingReceiver<mojom::RewardsPageHandler> receiver) {
  auto* profile = Profile::FromWebUI(web_ui());
  CHECK(profile);

  handler_ = std::make_unique<RewardsPageHandler>(
      std::move(receiver), MakeBubbleDelegate(*profile),
      RewardsServiceFactory::GetForProfile(profile),
#if BUILDFLAG(ENABLE_BRAVE_ADS)
      brave_ads::AdsServiceFactory::GetForProfile(profile),
#else
      nullptr,
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
      BraveAdaptiveCaptchaServiceFactory::GetForProfile(profile),
      profile->GetPrefs());
}

WEB_UI_CONTROLLER_TYPE_IMPL(RewardsPageUI)

}  // namespace brave_rewards
