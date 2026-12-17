/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/ios/browser/ui/webui/email_aliases/email_aliases_settings_ui_ios.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "brave/components/brave_account/brave_account_service.h"
#include "brave/components/brave_account/resources/grit/brave_account_resources_map.h"
#include "brave/components/email_aliases/email_aliases.mojom.h"
#include "brave/components/email_aliases/email_aliases_service.h"
#include "brave/components/email_aliases/features.h"
#include "brave/ios/browser/brave_account/brave_account_screen_opener.h"
#include "brave/ios/browser/brave_account/brave_account_service_factory_ios.h"
#include "brave/ios/browser/email_aliases/email_aliases_service_factory_ios.h"
#include "brave/ios/web/webui/brave_web_ui_ios_data_source.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_webui_strings.h"
#include "ios/chrome/browser/shared/model/profile/profile_ios.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/webui/web_ui_ios.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/base/webui/resource_path.h"
#include "ui/webui/webui_util.h"
#include "url/gurl.h"

namespace {

constexpr webui::ResourcePath kEmailAliasesSettingsResources[] = {
    {"email_aliases.bundle.js", IDR_EMAIL_ALIASES_BUNDLE_JS},
    {"email_aliases_settings.bundle.js", IDR_EMAIL_ALIASES_SETTINGS_BUNDLE_JS},
};

}  // namespace

EmailAliasesSettingsUIIOS::EmailAliasesSettingsUIIOS(web::WebUIIOS* web_ui,
                                                     const GURL& url)
    : web::WebUIIOSController(web_ui, url.GetHost()) {
  CHECK(email_aliases::features::IsEmailAliasesEnabled());

  auto* source = BraveWebUIIOSDataSource::CreateAndAdd(
      ProfileIOS::FromWebUIIOS(web_ui), url.GetHost());
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc,
      "script-src chrome://resources 'self' 'wasm-unsafe-eval';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline' chrome://resources chrome://theme;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::RequireTrustedTypesFor,
      "require-trusted-types-for 'script';");
  // The page contains a copy of Svelte (via Nala) which registers a policy
  // that duplicates the one registered by the main page.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::TrustedTypes,
      base::StrCat(
          {webui::kDefaultTrustedTypesPolicies, " 'allow-duplicates';"}));

  source->UseStringsJs();
  source->EnableReplaceI18nInJS();

  source->AddResourcePaths(kEmailAliasesSettingsResources);
  // Shared with the Brave Account page; provides the compact account row and
  // the page stylesheet.
  source->AddResourcePaths(kBraveAccountResources);
  source->SetDefaultResource(IDR_EMAIL_ALIASES_SETTINGS_HTML);

  source->AddLocalizedStrings(webui::kBraveAccountStrings);
  source->AddLocalizedStrings(webui::kBraveAccountSharedStrings);
  source->AddLocalizedStrings(webui::kBraveAccountSettingsStrings);
  source->AddLocalizedStrings(webui::kEmailAliasesStrings);

  AddInterface<email_aliases::mojom::EmailAliasesService>();
  AddInterface<email_aliases::mojom::EmailAliasesMetrics>();
  AddInterface<brave_account::mojom::Authentication>();
  AddInterface<brave_account::mojom::SettingsOpener>();
}

EmailAliasesSettingsUIIOS::~EmailAliasesSettingsUIIOS() {
  RemoveInterface<email_aliases::mojom::EmailAliasesService>();
  RemoveInterface<email_aliases::mojom::EmailAliasesMetrics>();
  RemoveInterface<brave_account::mojom::Authentication>();
  RemoveInterface<brave_account::mojom::SettingsOpener>();
}

void EmailAliasesSettingsUIIOS::OpenSettings(
    brave_account::mojom::SettingsPage page) {
  brave_account::OpenSettingsPage(CHECK_DEREF(web_ui()->GetWebState()), page);
}

void EmailAliasesSettingsUIIOS::BindInterface(
    mojo::PendingReceiver<email_aliases::mojom::EmailAliasesService> receiver) {
  email_aliases::EmailAliasesServiceFactoryIOS::BindForProfile(
      ProfileIOS::FromWebUIIOS(web_ui()), std::move(receiver));
}

void EmailAliasesSettingsUIIOS::BindInterface(
    mojo::PendingReceiver<email_aliases::mojom::EmailAliasesMetrics> receiver) {
  if (auto* service = email_aliases::EmailAliasesServiceFactoryIOS::GetFor(
          ProfileIOS::FromWebUIIOS(web_ui()))) {
    service->metrics().BindInterface(std::move(receiver));
  }
}

void EmailAliasesSettingsUIIOS::BindInterface(
    mojo::PendingReceiver<brave_account::mojom::Authentication> receiver) {
  CHECK_DEREF(brave_account::BraveAccountServiceFactoryIOS::GetFor(
                  ProfileIOS::FromWebUIIOS(web_ui())))
      .BindInterface(std::move(receiver));
}

void EmailAliasesSettingsUIIOS::BindInterface(
    mojo::PendingReceiver<brave_account::mojom::SettingsOpener> receiver) {
  settings_opener_receiver_.reset();
  settings_opener_receiver_.Bind(std::move(receiver));
}

template <typename Interface>
void EmailAliasesSettingsUIIOS::AddInterface() {
  web_ui()->GetWebState()->GetInterfaceBinderForMainFrame()->AddInterface(
      base::BindRepeating(static_cast<void (EmailAliasesSettingsUIIOS::*)(
                              mojo::PendingReceiver<Interface>)>(
                              &EmailAliasesSettingsUIIOS::BindInterface),
                          base::Unretained(this)));
}

template <typename Interface>
void EmailAliasesSettingsUIIOS::RemoveInterface() {
  web_ui()->GetWebState()->GetInterfaceBinderForMainFrame()->RemoveInterface(
      Interface::Name_);
}
