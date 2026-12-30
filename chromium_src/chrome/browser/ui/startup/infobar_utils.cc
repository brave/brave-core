/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "build/build_config.h"
#include "chrome/browser/infobars/browser_infobar_manager.h"
#include "chrome/browser/ui/session_crashed_bubble.h"
#include "components/infobars/core/infobar_delegate.h"
#include "components/tabs/public/tab_interface.h"

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
#include "brave/browser/ui/startup/brave_obsolete_system_infobar_delegate.h"
#include "components/infobars/content/content_infobar_manager.h"
#endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)

namespace {

// Windows and macOS show Brave's obsolete system infobar, which the
// centralized infobar framework can't host, in place of upstream's.
void ShowObsoleteSystemInfoBarBrave(
    infobars::BrowserInfoBarManager* manager,
    tabs::TabInterface* tab,
    infobars::InfoBarDelegate::InfoBarIdentifier identifier) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
  BraveObsoleteSystemInfoBarDelegate::Create(
      infobars::ContentInfoBarManager::FromWebContents(tab->GetContents()));
#else
  manager->Show(tab, identifier);
#endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
}

}  // namespace

#include <chrome/browser/ui/startup/infobar_utils.cc>
