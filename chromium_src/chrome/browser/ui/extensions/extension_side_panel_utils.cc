/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "build/build_config.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "content/public/browser/web_contents.h"
#include "extensions/common/extension_id.h"

#if BUILDFLAG(IS_ANDROID)
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/browser/ui/extensions/extension_action_view_model.h"
#include "chrome/browser/ui/extensions/extensions_container.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "components/tabs/public/tab_interface.h"
#endif  // BUILDFLAG(IS_ANDROID)

namespace extensions {
namespace {

// Phones have no side panel UI, so the extension's popup sheet shows the side
// panel instead.
bool ShowsSidePanelAsPopup(BrowserWindowInterface* browser_window) {
#if BUILDFLAG(IS_ANDROID)
  return browser_window && !SidePanelUI::From(browser_window);
#else
  return false;
#endif
}

#if BUILDFLAG(IS_ANDROID)
ExtensionActionViewModel* GetAction(BrowserWindowInterface& browser_window,
                                    const ExtensionId& extension_id) {
  ExtensionsContainer* const container =
      ExtensionsContainer::From(browser_window);
  return static_cast<ExtensionActionViewModel*>(
      container ? container->GetActionForId(extension_id) : nullptr);
}
#endif  // BUILDFLAG(IS_ANDROID)

// Shows the side panel in the popup sheet if it's for the active tab or
// `web_contents` is null. Returns whether it was handled here.
bool MaybeShowSidePanelAsPopup(BrowserWindowInterface* browser_window,
                               const ExtensionId& extension_id,
                               content::WebContents* web_contents) {
  if (!ShowsSidePanelAsPopup(browser_window)) {
    return false;
  }
#if BUILDFLAG(IS_ANDROID)
  if (web_contents) {
    TabListInterface* const tab_list = TabListInterface::From(browser_window);
    tabs::TabInterface* const active_tab =
        tab_list ? tab_list->GetActiveTab() : nullptr;
    if (!active_tab || active_tab->GetContents() != web_contents) {
      return true;
    }
  }
  if (ExtensionActionViewModel* const action =
          GetAction(*browser_window, extension_id)) {
    action->ShowSidePanelAsPopup();
  }
#endif  // BUILDFLAG(IS_ANDROID)
  return true;
}

// Closes the side panel shown in the popup sheet for `web_contents`, or the
// global one if it's null. Returns whether it was handled here.
bool MaybeCloseSidePanelPopup(BrowserWindowInterface* browser_window,
                              const ExtensionId& extension_id,
                              content::WebContents* web_contents) {
  if (!ShowsSidePanelAsPopup(browser_window)) {
    return false;
  }
#if BUILDFLAG(IS_ANDROID)
  if (ExtensionActionViewModel* const action =
          GetAction(*browser_window, extension_id)) {
    action->CloseSidePanelPopup(web_contents);
  }
#endif  // BUILDFLAG(IS_ANDROID)
  return true;
}

}  // namespace
}  // namespace extensions

#include <chrome/browser/ui/extensions/extension_side_panel_utils.cc>
