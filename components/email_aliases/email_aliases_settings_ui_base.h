/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_BASE_H_
#define BRAVE_COMPONENTS_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_BASE_H_

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/containers/span.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/strings/strcat.h"
#include "brave/components/brave_account/brave_account_service.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/resources/grit/brave_account_resources_map.h"
#include "brave/components/email_aliases/constants.h"
#include "brave/components/email_aliases/email_aliases.mojom.h"
#include "brave/components/email_aliases/email_aliases_service.h"
#include "brave/components/email_aliases/features.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_webui_strings.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/base/webui/resource_path.h"
#include "ui/webui/webui_util.h"

namespace email_aliases {

inline constexpr webui::ResourcePath kEmailAliasesSettingsResources[] = {
    {"email_aliases.bundle.js", IDR_EMAIL_ALIASES_BUNDLE_JS},
    {"email_aliases_settings.bundle.js", IDR_EMAIL_ALIASES_SETTINGS_BUNDLE_JS},
};

}  // namespace email_aliases

// Template base class for the Email Aliases settings WebUI controllers.
//
// Intended to be subclassed with the appropriate WebUIDataSource and service
// factory types. Subclasses only need to implement
// `brave_account::mojom::SettingsOpener::OpenSettings()`.
template <typename WebUIDataSource,
          typename EmailAliasesServiceFactory,
          typename BraveAccountServiceFactory>
class EmailAliasesSettingsUIBase : public brave_account::mojom::SettingsOpener {
 public:
  template <typename Profile>
  explicit EmailAliasesSettingsUIBase(
      Profile* profile,
      base::OnceCallback<void(WebUIDataSource*,
                              base::span<const webui::ResourcePath>,
                              int)> setup_webui_data_source = base::DoNothing())
      : email_aliases_service_(
            EmailAliasesServiceFactory::GetServiceForProfile(profile)),
        brave_account_service_(
            CHECK_DEREF(BraveAccountServiceFactory::GetFor(profile))) {
    CHECK(email_aliases::features::IsEmailAliasesEnabled());

    auto* source = WebUIDataSource::CreateAndAdd(
        profile, email_aliases::kEmailAliasesSettingsHost);
    std::move(setup_webui_data_source)
        .Run(source, email_aliases::kEmailAliasesSettingsResources,
             IDR_EMAIL_ALIASES_SETTINGS_HTML);
    SetupWebUIDataSource(source);
  }

  EmailAliasesSettingsUIBase(const EmailAliasesSettingsUIBase&) = delete;
  EmailAliasesSettingsUIBase& operator=(const EmailAliasesSettingsUIBase&) =
      delete;

  ~EmailAliasesSettingsUIBase() override = default;

  void BindInterface(
      mojo::PendingReceiver<email_aliases::mojom::EmailAliasesService>
          pending_receiver) {
    if (email_aliases_service_) {
      email_aliases_service_->BindInterface(std::move(pending_receiver));
    }
  }

  void BindInterface(
      mojo::PendingReceiver<email_aliases::mojom::EmailAliasesMetrics>
          pending_receiver) {
    if (email_aliases_service_) {
      email_aliases_service_->metrics().BindInterface(
          std::move(pending_receiver));
    }
  }

  void BindInterface(mojo::PendingReceiver<brave_account::mojom::Authentication>
                         pending_receiver) {
    brave_account_service_->BindInterface(std::move(pending_receiver));
  }

  void BindInterface(mojo::PendingReceiver<brave_account::mojom::SettingsOpener>
                         pending_receiver) {
    settings_opener_receiver_.reset();
    settings_opener_receiver_.Bind(std::move(pending_receiver));
  }

 private:
  void SetupWebUIDataSource(WebUIDataSource* source) {
    source->OverrideContentSecurityPolicy(
        network::mojom::CSPDirectiveName::ScriptSrc,
        "script-src chrome://resources 'self' 'wasm-unsafe-eval';");
    source->OverrideContentSecurityPolicy(
        network::mojom::CSPDirectiveName::StyleSrc,
        "style-src 'self' 'unsafe-inline' chrome://resources chrome://theme;");
    source->OverrideContentSecurityPolicy(
        network::mojom::CSPDirectiveName::RequireTrustedTypesFor,
        "require-trusted-types-for 'script';");
    source->OverrideContentSecurityPolicy(
        network::mojom::CSPDirectiveName::TrustedTypes,
        base::StrCat(
            {webui::kDefaultTrustedTypesPolicies, " 'allow-duplicates';"}));

    source->UseStringsJs();
    source->EnableReplaceI18nInJS();

    source->AddResourcePaths(email_aliases::kEmailAliasesSettingsResources);
    // Shared with the Brave Account page, provides the compact account row and
    // the page stylesheet.
    source->AddResourcePaths(kBraveAccountResources);
    source->SetDefaultResource(IDR_EMAIL_ALIASES_SETTINGS_HTML);

    source->AddLocalizedStrings(webui::kBraveAccountStrings);
    source->AddLocalizedStrings(webui::kBraveAccountSharedStrings);
    source->AddLocalizedStrings(webui::kBraveAccountSettingsStrings);
    source->AddLocalizedStrings(webui::kEmailAliasesStrings);

    constexpr bool is_mobile = BUILDFLAG(IS_ANDROID) || BUILDFLAG(IS_IOS);
    source->AddBoolean("isEmailAliasesOnMobile", is_mobile);
  }

  const raw_ptr<email_aliases::EmailAliasesService> email_aliases_service_;
  const raw_ref<brave_account::BraveAccountService> brave_account_service_;
  mojo::Receiver<brave_account::mojom::SettingsOpener>
      settings_opener_receiver_{this};
};

#endif  // BRAVE_COMPONENTS_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_BASE_H_
