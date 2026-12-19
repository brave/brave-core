/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/email_aliases/email_aliases_settings_ui_android.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/strings/strcat.h"
#include "brave/browser/brave_account/brave_account_service_factory.h"
#include "brave/browser/email_aliases/email_aliases_service_factory.h"
#include "brave/browser/ui/brave_account/brave_account_settings_opener_android.h"
#include "brave/components/brave_account/brave_account_service.h"
#include "brave/components/brave_account/resources/grit/brave_account_resources_map.h"
#include "brave/components/email_aliases/constants.h"
#include "brave/components/email_aliases/email_aliases.mojom.h"
#include "brave/components/email_aliases/email_aliases_service.h"
#include "brave/components/email_aliases/features.h"
#include "chrome/browser/profiles/profile.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_webui_strings.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/base/webui/resource_path.h"
#include "ui/webui/webui_util.h"

namespace {

constexpr webui::ResourcePath kEmailAliasesSettingsResources[] = {
    {"email_aliases.bundle.js", IDR_EMAIL_ALIASES_BUNDLE_JS},
    {"email_aliases_settings.bundle.js", IDR_EMAIL_ALIASES_SETTINGS_BUNDLE_JS},
};

}  // namespace

EmailAliasesSettingsUIAndroid::EmailAliasesSettingsUIAndroid(
    content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  CHECK(email_aliases::features::IsEmailAliasesEnabled());

  auto* profile = Profile::FromWebUI(web_ui);
  auto* source = content::WebUIDataSource::CreateAndAdd(
      profile, email_aliases::kEmailAliasesSettingsHost);
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline' chrome://resources chrome://theme;");
  webui::SetupWebUIDataSource(source, kEmailAliasesSettingsResources,
                              IDR_EMAIL_ALIASES_SETTINGS_HTML);
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::TrustedTypes,
      base::StrCat(
          {webui::kDefaultTrustedTypesPolicies, " 'allow-duplicates';"}));
  source->AddResourcePaths(kBraveAccountResources);
  source->AddLocalizedStrings(webui::kBraveAccountStrings);
  source->AddLocalizedStrings(webui::kBraveAccountSharedStrings);
  source->AddLocalizedStrings(webui::kBraveAccountSettingsStrings);
  source->AddLocalizedStrings(webui::kEmailAliasesStrings);
  source->AddBoolean("isEmailAliasesOnMobile", true);
}

EmailAliasesSettingsUIAndroid::~EmailAliasesSettingsUIAndroid() = default;

void EmailAliasesSettingsUIAndroid::BindInterface(
    mojo::PendingReceiver<email_aliases::mojom::EmailAliasesService> receiver) {
  email_aliases::EmailAliasesServiceFactory::BindForProfile(
      Profile::FromWebUI(web_ui()), std::move(receiver));
}

void EmailAliasesSettingsUIAndroid::BindInterface(
    mojo::PendingReceiver<email_aliases::mojom::EmailAliasesMetrics> receiver) {
  auto* service =
      email_aliases::EmailAliasesServiceFactory::GetServiceForProfile(
          Profile::FromWebUI(web_ui()));
  if (service) {
    service->metrics().BindInterface(std::move(receiver));
  }
}

void EmailAliasesSettingsUIAndroid::BindInterface(
    mojo::PendingReceiver<brave_account::mojom::Authentication> receiver) {
  auto* brave_account_service =
      brave_account::BraveAccountServiceFactory::GetFor(
          Profile::FromWebUI(web_ui()));
  CHECK_DEREF(brave_account_service).BindInterface(std::move(receiver));
}

void EmailAliasesSettingsUIAndroid::BindInterface(
    mojo::PendingReceiver<brave_account::mojom::SettingsOpener>
        pending_receiver) {
  settings_opener_receiver_.reset();
  settings_opener_receiver_.Bind(std::move(pending_receiver));
}

void EmailAliasesSettingsUIAndroid::OpenSettings(
    brave_account::mojom::SettingsPage page) {
  brave_account::OpenSettingsPage(CHECK_DEREF(web_ui()->GetWebContents()),
                                  page);
}

WEB_UI_CONTROLLER_TYPE_IMPL(EmailAliasesSettingsUIAndroid)

EmailAliasesSettingsUIAndroidConfig::EmailAliasesSettingsUIAndroidConfig()
    : content::DefaultWebUIConfig<EmailAliasesSettingsUIAndroid>(
          content::kChromeUIScheme,
          email_aliases::kEmailAliasesSettingsHost) {}
