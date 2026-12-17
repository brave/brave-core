/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_BRAVE_BROWSER_COMMAND_CONTROLLER_H_
#define BRAVE_BROWSER_UI_BRAVE_BROWSER_COMMAND_CONTROLLER_H_

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/command_updater_impl.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/mojom/window_open_disposition.mojom-forward.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/components/brave_vpn/browser/brave_vpn_service_observer.h"
#endif

class BraveAppMenuBrowserTest;
class BraveAppMenuModelBrowserTest;
class BraveBrowserCommandControllerTest;
class BrowserWindowInterface;
enum class TabChangeType;

namespace content {
class WebContents;
}

// This namespace is needed for a chromium_src override
namespace chrome {

class BraveBrowserCommandController : public chrome::BrowserCommandController
#if BUILDFLAG(ENABLE_BRAVE_VPN)
    ,
                                      public brave_vpn::BraveVpnServiceObserver
#endif
{
 public:
  explicit BraveBrowserCommandController(BrowserWindowInterface* bwi);
  BraveBrowserCommandController(const BraveBrowserCommandController&) = delete;
  BraveBrowserCommandController& operator=(
      const BraveBrowserCommandController&) = delete;
  ~BraveBrowserCommandController() override;

#if BUILDFLAG(ENABLE_TOR)
  void UpdateCommandForTor();
#endif

 protected:
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;
  void OnTabPinnedStateChanged(tabs::TabHandle tab) override;
  void OnTabAudioChanged(tabs::TabInterface* tab) override;
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabGroupChanged(const TabGroupChange& change) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;
  void UpdateCommandsForFullscreenMode() override;

 private:
  friend class ::BraveAppMenuBrowserTest;
  friend class ::BraveAppMenuModelBrowserTest;
  friend class ::BraveBrowserCommandControllerTest;

  // Overriden from CommandUpdater:
  bool SupportsCommand(int id) const override;
  bool IsCommandEnabled(int id) const override;
  bool ExecuteCommandWithDispositionAndContext(
      int id,
      ui::mojom::WindowOpenDisposition disposition,
      std::optional<actions::ActionInvocationContext> context,
      base::TimeTicks time_stamp) override;
  void AddCommandObserver(int id, CommandObserver* observer) override;
  void RemoveCommandObserver(int id, CommandObserver* observer) override;
  void RemoveCommandObserver(CommandObserver* observer) override;
  bool UpdateCommandEnabled(int id, bool state) override;

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  // brave_vpn::BraveVpnServiceObserver overrides:
  void OnPurchasedStateChanged(
      brave_vpn::mojom::PurchasedState state,
      const std::optional<std::string>& description) override;
#endif

  void InitBraveCommandState();
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  void UpdateCommandForBraveRewards();
#endif
  void UpdateCommandForWebcompatReporter();
  void UpdateCommandForBraveSync();
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  void UpdateCommandForBraveWallet();
#endif
  void UpdateCommandForSidebar();
  void UpdateCommandForAIChat();
  void UpdateCommandForBraveVPN();
  void UpdateCommandForPlaylist();
  void UpdateCommandForWaybackMachine();
  // Captures the active tab for IDC_SCREENSHOT_* without showing the bubble.
  void ExecuteScreenshotCapture(int id);
  void UpdateCommandsForTabs();
  void UpdateCommandsForAudio();
  void UpdateCommandsForSend();
  // Enables IDC_BLOCK_ELEMENTS only when the active tab is an http(s) page,
  // where the element picker can run.
  void UpdateCommandForBlockElements();
  // Enables IDC_TOGGLE_NIGHT_MODE_FOR_SITE only when the active tab's site can
  // be excluded from Night Mode.
  void UpdateCommandForNightMode();
  void UpdateCommandsForPin();
  void UpdateCommandForFocusMode();
  void UpdateCommandForSplitView();

  bool ExecuteBraveCommandWithDisposition(
      int id,
      ui::mojom::WindowOpenDisposition disposition,
      std::optional<actions::ActionInvocationContext> context,
      base::TimeTicks time_stamp);

  // Switches the tab strip mode and updates the layout for it.
  void ToggleVerticalTabStrip();
#if BUILDFLAG(IS_MAC)
  void ToggleVerticalTabsWhileFullscreen();
  void ApplyPendingVerticalTabsToggle();
#endif

  PrefChangeRegistrar pref_change_registrar_;
  const raw_ref<BrowserWindowInterface> browser_;

  CommandUpdaterImpl brave_command_updater_;

#if BUILDFLAG(IS_MAC)
  // The vertical tabs mode requested while the window was fullscreen, applied
  // when it leaves fullscreen. Unset when there's nothing to apply.
  std::optional<bool> pending_vertical_tabs_enabled_;

  base::WeakPtrFactory<BraveBrowserCommandController> weak_factory_{this};
#endif
};

}  // namespace chrome

#endif  // BRAVE_BROWSER_UI_BRAVE_BROWSER_COMMAND_CONTROLLER_H_
