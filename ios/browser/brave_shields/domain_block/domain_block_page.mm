// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_shields/domain_block/domain_block_page.h"

#include <utility>

#include "base/values.h"
#include "brave/ios/browser/brave_shields/domain_block/domain_block_controller_client.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_strings.h"
#include "components/security_interstitials/core/metrics_helper.h"
#include "components/security_interstitials/core/utils.h"
#include "ios/components/ui_util/dynamic_type_util.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/base/webui/web_ui_util.h"
#include "url/origin.h"

namespace brave_shields {

DomainBlockPage::DomainBlockPage(
    web::WebState* web_state,
    const GURL& request_url,
    std::unique_ptr<DomainBlockControllerClient> client)
    : IOSSecurityInterstitialPage(web_state, request_url, client.get()),
      controller_(std::move(client)) {}

DomainBlockPage::~DomainBlockPage() = default;

std::string DomainBlockPage::GetHtmlContents() const {
  base::DictValue load_time_data;
  // Read by interstitial_common.js to force a reload when restored from cache.
  load_time_data.Set("url_to_reload", request_url().spec());
  PopulateInterstitialStrings(load_time_data);
  webui::SetLoadTimeDataDefaults(controller_->GetApplicationLocale(),
                                 &load_time_data);
  security_interstitials::AdjustFontSize(
      load_time_data, ui_util::SystemSuggestedFontSizeMultiplier());
  std::string html =
      ui::ResourceBundle::GetSharedInstance().LoadDataResourceString(
          IDR_DOMAIN_BLOCK_INTERSTITIAL_HTML);
  webui::AppendWebUiCssTextDefaults(&html);
  return webui::GetLocalizedHtml(html, load_time_data);
}

void DomainBlockPage::HandleCommand(
    security_interstitials::SecurityInterstitialCommand command) {
  switch (command) {
    case security_interstitials::CMD_DONT_PROCEED:
      controller_->metrics_helper()->RecordUserDecision(
          security_interstitials::MetricsHelper::DONT_PROCEED);
      controller_->GoBack();
      break;
    case security_interstitials::CMD_PROCEED:
      controller_->metrics_helper()->RecordUserDecision(
          security_interstitials::MetricsHelper::PROCEED);
      controller_->Proceed();
      break;
    default:
      break;
  }
}

bool DomainBlockPage::ShouldCreateNewNavigation() const {
  return true;
}

void DomainBlockPage::PopulateInterstitialStrings(
    base::DictValue& load_time_data) const {
  load_time_data.Set("tabTitle",
                     l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_TITLE));
  load_time_data.Set("heading",
                     l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_HEADING));
  load_time_data.Set(
      "primaryParagraph",
      l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_PRIMARY_PARAGRAPH));
  load_time_data.Set("domain", url::Origin::Create(request_url()).Serialize());
  load_time_data.Set("explanationParagraph",
                     l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_EXPLANATION));
  // Must be set even though the checkbox is hidden; site exemptions aren't
  // supported on iOS.
  load_time_data.Set(
      "dontWarnAgainText",
      l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_DONT_WARN_AGAIN_BUTTON));
  load_time_data.Set("showDontWarnAgainCheckbox", false);
  load_time_data.Set(
      "proceedAnywayText",
      l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_PROCEED_ANYWAY_BUTTON));
  load_time_data.Set(
      "goBackText", l10n_util::GetStringUTF16(IDS_DOMAIN_BLOCK_GO_BACK_BUTTON));
}

}  // namespace brave_shields
