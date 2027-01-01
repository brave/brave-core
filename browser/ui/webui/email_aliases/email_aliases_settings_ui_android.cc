/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/email_aliases/email_aliases_settings_ui_android.h"

#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "brave/browser/ui/brave_account/brave_account_settings_opener_android.h"
#include "brave/components/email_aliases/constants.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/common/url_constants.h"
#include "ui/webui/webui_util.h"

EmailAliasesSettingsUIAndroid::EmailAliasesSettingsUIAndroid(
    content::WebUI* web_ui)
    : EmailAliasesSettingsUIBase(Profile::FromWebUI(web_ui),
                                 base::BindOnce(&webui::SetupWebUIDataSource)),
      content::WebUIController(web_ui) {}

EmailAliasesSettingsUIAndroid::~EmailAliasesSettingsUIAndroid() = default;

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
