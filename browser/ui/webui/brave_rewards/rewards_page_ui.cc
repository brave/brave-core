/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_rewards/rewards_page_ui.h"

#include <utility>

#include "base/check.h"
#include "base/memory/raw_ref.h"
#include "brave/browser/brave_adaptive_captcha/brave_adaptive_captcha_service_factory.h"
#include "brave/browser/brave_rewards/rewards_service_factory.h"
#include "brave/browser/ui/webui/brave_rewards/rewards_page_data_source.h"
#include "brave/browser/ui/webui/brave_rewards/rewards_page_handler.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"

#if BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/android/brave_rewards/rewards_page_helper.h"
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
  explicit AndroidBubbleDelegate(content::WebContents& web_contents)
      : web_contents_(web_contents) {}
  ~AndroidBubbleDelegate() override = default;

  void ShowUI() override {}

  void OpenTab(const std::string& url) override {
    brave_rewards::OpenURLForRewardsPage(*web_contents_, url);
  }

  std::string GetPublisherIdForActiveTab() override { return ""; }

 private:
  const raw_ref<content::WebContents> web_contents_;
};

std::unique_ptr<RewardsPageHandler::BubbleDelegate> MakeBubbleDelegate(
    content::WebContents& web_contents) {
  return std::make_unique<AndroidBubbleDelegate>(web_contents);
}

#else

std::unique_ptr<RewardsPageHandler::BubbleDelegate> MakeBubbleDelegate(
    content::WebContents&) {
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
      std::move(receiver), MakeBubbleDelegate(*web_ui()->GetWebContents()),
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
