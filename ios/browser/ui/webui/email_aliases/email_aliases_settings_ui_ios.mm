/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/ios/browser/ui/webui/email_aliases/email_aliases_settings_ui_ios.h"

#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "brave/components/email_aliases/email_aliases.mojom.h"
#include "brave/ios/browser/brave_account/brave_account_screen_opener.h"
#include "ios/chrome/browser/shared/model/profile/profile_ios.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/webui/web_ui_ios.h"
#include "url/gurl.h"

EmailAliasesSettingsUIIOS::EmailAliasesSettingsUIIOS(web::WebUIIOS* web_ui,
                                                     const GURL& url)
    : EmailAliasesSettingsUIBase(ProfileIOS::FromWebUIIOS(web_ui)),
      web::WebUIIOSController(web_ui, url.GetHost()) {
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
