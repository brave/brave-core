/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_ANDROID_H_
#define BRAVE_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_ANDROID_H_

#include "brave/browser/brave_account/brave_account_service_factory.h"
#include "brave/browser/email_aliases/email_aliases_service_factory.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/email_aliases/email_aliases_settings_ui_base.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/webui_config.h"

namespace content {
class WebUI;
}  // namespace content

class EmailAliasesSettingsUIAndroid
    : public EmailAliasesSettingsUIBase<
          content::WebUIDataSource,
          email_aliases::EmailAliasesServiceFactory,
          brave_account::BraveAccountServiceFactory>,
      public content::WebUIController {
 public:
  using EmailAliasesSettingsUIBase::BindInterface;

  explicit EmailAliasesSettingsUIAndroid(content::WebUI* web_ui);
  ~EmailAliasesSettingsUIAndroid() override;

 private:
  // brave_account::mojom::SettingsOpener:
  void OpenSettings(brave_account::mojom::SettingsPage page) override;

 public:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class EmailAliasesSettingsUIAndroidConfig
    : public content::DefaultWebUIConfig<EmailAliasesSettingsUIAndroid> {
 public:
  EmailAliasesSettingsUIAndroidConfig();
};

#endif  // BRAVE_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_ANDROID_H_
