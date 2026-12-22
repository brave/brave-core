/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_IOS_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_IOS_H_
#define BRAVE_IOS_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_IOS_H_

#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/email_aliases/email_aliases_settings_ui_base.h"
#include "brave/ios/browser/brave_account/brave_account_service_factory_ios.h"
#include "brave/ios/browser/email_aliases/email_aliases_service_factory_ios.h"
#include "brave/ios/web/webui/brave_web_ui_ios_data_source.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"

class GURL;

namespace web {
class WebUIIOS;
}

class EmailAliasesSettingsUIIOS
    : public EmailAliasesSettingsUIBase<
          BraveWebUIIOSDataSource,
          email_aliases::EmailAliasesServiceFactoryIOS,
          brave_account::BraveAccountServiceFactoryIOS>,
      public web::WebUIIOSController {
 public:
  EmailAliasesSettingsUIIOS(web::WebUIIOS* web_ui, const GURL& url);
  ~EmailAliasesSettingsUIIOS() override;

 private:
  using EmailAliasesSettingsUIBase::BindInterface;

  // brave_account::mojom::SettingsOpener:
  void OpenSettings(brave_account::mojom::SettingsPage page) override;

  template <typename Interface>
  void AddInterface();

  template <typename Interface>
  void RemoveInterface();
};

#endif  // BRAVE_IOS_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_IOS_H_
