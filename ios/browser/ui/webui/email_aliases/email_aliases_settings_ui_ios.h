/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_IOS_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_IOS_H_
#define BRAVE_IOS_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_IOS_H_

#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/email_aliases/email_aliases.mojom-forward.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

class GURL;

namespace web {
class WebUIIOS;
}

// brave://email-aliases: the Email Aliases settings page. Settings is native on
// iOS, so this is served as a standalone page.
class EmailAliasesSettingsUIIOS : public web::WebUIIOSController,
                                  public brave_account::mojom::SettingsOpener {
 public:
  EmailAliasesSettingsUIIOS(web::WebUIIOS* web_ui, const GURL& url);
  EmailAliasesSettingsUIIOS(const EmailAliasesSettingsUIIOS&) = delete;
  EmailAliasesSettingsUIIOS& operator=(const EmailAliasesSettingsUIIOS&) =
      delete;
  ~EmailAliasesSettingsUIIOS() override;

 private:
  // brave_account::mojom::SettingsOpener:
  void OpenSettings(brave_account::mojom::SettingsPage page) override;

  void BindInterface(
      mojo::PendingReceiver<email_aliases::mojom::EmailAliasesService>
          receiver);
  void BindInterface(
      mojo::PendingReceiver<email_aliases::mojom::EmailAliasesMetrics>
          receiver);
  void BindInterface(
      mojo::PendingReceiver<brave_account::mojom::Authentication> receiver);
  void BindInterface(
      mojo::PendingReceiver<brave_account::mojom::SettingsOpener> receiver);

  template <typename Interface>
  void AddInterface();

  template <typename Interface>
  void RemoveInterface();

  mojo::Receiver<brave_account::mojom::SettingsOpener>
      settings_opener_receiver_{this};
};

#endif  // BRAVE_IOS_BROWSER_UI_WEBUI_EMAIL_ALIASES_EMAIL_ALIASES_SETTINGS_UI_IOS_H_
