/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/brave_browser_command_controller.h"

#include <optional>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/containers/fixed_flat_set.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/metrics/user_metrics.h"
#include "base/notreached.h"
#include "base/task/sequenced_task_runner.h"
#include "base/types/to_address.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/profiles/profile_util.h"
#include "brave/browser/ui/brave_pages.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/focus_mode/focus_mode_utils.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
#include "brave/browser/ui/little_brave/little_brave_window.h"
#include "brave/browser/ui/screenshot/screenshot_controller.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/brave_tab_strip_model.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"
#include "brave/browser/ui/views/toolbar/screenshot_button.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wayback_machine/buildflags/buildflags.h"
#include "brave/components/commander/common/buildflags/buildflags.h"
#include "brave/components/commands/common/features.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/send_tab_to_self/send_tab_to_self_util.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/toasts/api/toast_id.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/sync/base/command_line_switches.h"
#include "content/public/browser/render_view_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/actions/actions.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ai_chat/ai_chat_utils.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#include "brave/browser/brave_vpn/vpn_utils.h"
#include "brave/components/brave_vpn/browser/brave_vpn_service.h"
#include "brave/components/brave_vpn/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER)
#include "brave/components/speedreader/common/features.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
#include "brave/browser/playlist/playlist_service_factory.h"
#include "brave/components/playlist/core/browser/utils.h"
#endif

#if BUILDFLAG(ENABLE_COMMANDER)
#include "brave/browser/ui/commander/commander_service.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_news/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_rewards/core/rewards_util.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/browser/email_aliases/email_aliases_service_factory.h"
#include "brave/browser/ui/email_aliases/email_aliases_controller.h"
#include "brave/components/email_aliases/features.h"
#endif

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#endif

namespace {

bool IsBraveCommands(int id) {
  return id >= IDC_BRAVE_COMMANDS_START && id <= IDC_BRAVE_COMMANDS_LAST;
}

bool IsBraveOverrideCommands(int id, const PrefService& pref_service) {
  if (id == IDC_TOGGLE_VERTICAL_TABS &&
      tabs::IsUpstreamVerticalTabsForceEnabled()) {
    // The upstream vertical tab strip is active, so the toggle must go through
    // the upstream command controller (which drives the upstream
    // VerticalTabStripStateController). brave::ToggleVerticalTabStrip() would
    // toggle Brave's own pref, which has no effect on the upstream strip.
    return false;
  }
  if (id == IDC_CYCLE_TO_NEXT_TAB || id == IDC_CYCLE_TO_PREV_TAB) {
    // Brave cycles through the whole MRU list while Ctrl is held, whereas
    // upstream's CycleToMruTab() toggles between two tabs. When the pref is
    // off, let upstream handle it so Ctrl-Tab falls back to adjacent-tab
    // navigation.
    return pref_service.GetBoolean(prefs::kCtrlTabMru);
  }
  static constexpr auto kOverrideCommands = base::MakeFixedFlatSet<int>({
      IDC_NEW_WINDOW,
      IDC_NEW_INCOGNITO_WINDOW,
      IDC_TOGGLE_VERTICAL_TABS,
      IDC_SHARING_HUB_SCREENSHOT,
  });
  return kOverrideCommands.contains(id);
}

#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
void InvokeAction(actions::ActionId id, actions::ActionItem* scope) {
  actions::ActionManager::Get().FindAction(id, scope)->InvokeAction();
}
#endif

}  // namespace

namespace chrome {

BraveBrowserCommandController::BraveBrowserCommandController(
    BrowserWindowInterface* bwi)
    : BrowserCommandController(bwi),
      browser_(*bwi),
      brave_command_updater_(nullptr) {
  InitBraveCommandState();
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  if (auto* vpn_service = brave_vpn::BraveVpnServiceFactory::GetForProfile(
          browser_->GetProfile())) {
    brave_vpn::BraveVpnServiceObserver::Observe(vpn_service);
  }
#endif
}

BraveBrowserCommandController::~BraveBrowserCommandController() = default;

void BraveBrowserCommandController::OnTabChangedAt(tabs::TabInterface* tab,
                                                   TabChangeType change_type) {
  UpdateCommandEnabled(IDC_CLOSE_DUPLICATE_TABS,
                       brave::HasDuplicatesOfActiveTab(&*browser_));
  UpdateCommandEnabled(IDC_CLOSE_ALL_DUPLICATE_TABS,
                       brave::HasAnyDuplicateTabs(&*browser_));
  UpdateCommandsForTabs();
  UpdateCommandsForSend();
  UpdateCommandForBlockElements();
}

void BraveBrowserCommandController::OnTabPinnedStateChanged(
    tabs::TabHandle tab) {
  BrowserCommandController::OnTabPinnedStateChanged(tab);
  UpdateCommandsForPin();
}

void BraveBrowserCommandController::OnTabAudioChanged(tabs::TabInterface* tab) {
  BrowserCommandController::OnTabAudioChanged(tab);
  UpdateCommandsForAudio();
}

void BraveBrowserCommandController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  BrowserCommandController::OnTabStripModelChanged(tab_strip_model, change,
                                                   selection);

  UpdateCommandEnabled(IDC_WINDOW_CLOSE_TABS_TO_LEFT,
                       brave::CanCloseTabsToLeft(&*browser_));
  UpdateCommandEnabled(IDC_CLOSE_DUPLICATE_TABS,
                       brave::HasDuplicatesOfActiveTab(&*browser_));
  UpdateCommandEnabled(IDC_CLOSE_ALL_DUPLICATE_TABS,
                       brave::HasAnyDuplicateTabs(&*browser_));
  UpdateCommandsForTabs();
  UpdateCommandsForAudio();
  UpdateCommandsForSend();
  UpdateCommandsForPin();
  UpdateCommandForBlockElements();

  if (browser_->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL &&
      selection.active_tab_changed()) {
    UpdateCommandForSplitView();
  }
}

void BraveBrowserCommandController::OnSplitTabChanged(
    const SplitTabChange& change) {
  UpdateCommandForSplitView();
}

void BraveBrowserCommandController::OnTabGroupChanged(
    const TabGroupChange& change) {
  UpdateCommandsForTabs();
}

bool BraveBrowserCommandController::SupportsCommand(int id) const {
  return IsBraveCommands(id) ? brave_command_updater_.SupportsCommand(id)
                             : BrowserCommandController::SupportsCommand(id);
}

bool BraveBrowserCommandController::IsCommandEnabled(int id) const {
  if (id == IDC_COMMANDER) {
    // When the display mode of the toolbar isn't normal, the omnibox is set to
    // readonly. This is checked here as the browser view isn't not fully
    // initialized in InitBraveCommandState().
    auto* browser_view =
        BraveBrowserView::GetBrowserViewForBrowser(base::to_address(browser_));
    if (!browser_view) {
      // Can be null in tests.
      return false;
    }
    return brave_command_updater_.IsCommandEnabled(id) &&
           browser_view->toolbar()->display_mode() ==
               ToolbarView::DisplayMode::kNormal;
  }

  return IsBraveCommands(id) ? brave_command_updater_.IsCommandEnabled(id)
                             : BrowserCommandController::IsCommandEnabled(id);
}

bool BraveBrowserCommandController::ExecuteCommandWithDispositionAndContext(
    int id,
    ui::mojom::WindowOpenDisposition disposition,
    std::optional<actions::ActionInvocationContext> context,
    base::TimeTicks time_stamp) {
  // IDC_NEW_SPLIT_TAB splits the active tab, and the web panel's tab must never
  // join a split. Refuse here rather than disabling the command: its enabled
  // state is owned by upstream, which re-enables it from tab strip
  // notifications Brave doesn't all observe, so the disable would go stale.
  if (id == IDC_NEW_SPLIT_TAB &&
      sidebar::IsWebPanelTabActive(base::to_address(browser_))) {
    return true;
  }

  // In Little Brave windows, "Show as tab" moves the page into a normal window
  // instead of a new one. On Windows and Linux, Ctrl+Shift+O (the Bookmarks
  // Manager shortcut, which isn't offered in these windows) does the same.
  if (little_brave::IsLittleBrowser(base::to_address(browser_)) &&
      (id == IDC_SHOW_AS_TAB
#if !BUILDFLAG(IS_MAC)
       || id == IDC_SHOW_BOOKMARK_MANAGER
#endif
       )) {
    id = IDC_OPEN_LITTLE_BRAVE_IN_BRAVE;
  }

  return IsBraveCommands(id) || IsBraveOverrideCommands(
                                    id, *browser_->GetProfile()->GetPrefs())
             ? ExecuteBraveCommandWithDisposition(
                   id, disposition, std::move(context), time_stamp)
             : BrowserCommandController::
                   ExecuteCommandWithDispositionAndContext(
                       id, disposition, std::move(context), time_stamp);
}

void BraveBrowserCommandController::AddCommandObserver(
    int id,
    CommandObserver* observer) {
  IsBraveCommands(id)
      ? brave_command_updater_.AddCommandObserver(id, observer)
      : BrowserCommandController::AddCommandObserver(id, observer);
}

void BraveBrowserCommandController::RemoveCommandObserver(
    int id,
    CommandObserver* observer) {
  IsBraveCommands(id)
      ? brave_command_updater_.RemoveCommandObserver(id, observer)
      : BrowserCommandController::RemoveCommandObserver(id, observer);
}

void BraveBrowserCommandController::RemoveCommandObserver(
    CommandObserver* observer) {
  brave_command_updater_.RemoveCommandObserver(observer);
  BrowserCommandController::RemoveCommandObserver(observer);
}

bool BraveBrowserCommandController::UpdateCommandEnabled(int id, bool state) {
  return IsBraveCommands(id)
             ? brave_command_updater_.UpdateCommandEnabled(id, state)
             : BrowserCommandController::UpdateCommandEnabled(id, state);
}

void BraveBrowserCommandController::InitBraveCommandState() {
  // Sync, Rewards, and Wallet pages don't work in tor(guest) sessions.
  // They also don't work in private windows but they are redirected
  // to a normal window in this case.
  const bool is_guest_session = browser_->GetProfile()->IsGuestSession();
  if (!is_guest_session) {
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
    UpdateCommandForBraveRewards();
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    UpdateCommandForBraveWallet();
#endif
    if (syncer::IsSyncAllowedByFlag()) {
      UpdateCommandForBraveSync();
    }
  }
  UpdateCommandForWebcompatReporter();
#if BUILDFLAG(ENABLE_TOR)
  UpdateCommandForTor();
#endif
  UpdateCommandForSidebar();
  UpdateCommandForBraveVPN();
  UpdateCommandForPlaylist();
  UpdateCommandForWaybackMachine();
  pref_change_registrar_.Init(browser_->GetProfile()->GetPrefs());

  if (!is_guest_session) {
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
    pref_change_registrar_.Add(
        brave_rewards::prefs::kDisabledByPolicy,
        base::BindRepeating(
            &BraveBrowserCommandController::UpdateCommandForBraveRewards,
            base::Unretained(this)));
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    pref_change_registrar_.Add(
        brave_wallet::kBraveWalletDisabledByPolicy,
        base::BindRepeating(
            &BraveBrowserCommandController::UpdateCommandForBraveWallet,
            base::Unretained(this)));
#endif
  }

#if BUILDFLAG(ENABLE_AI_CHAT)
  UpdateCommandForAIChat();
  if (ai_chat::IsAllowedForContext(browser_->GetProfile(), false)) {
    pref_change_registrar_.Add(
        ai_chat::prefs::kEnabledByPolicy,
        base::BindRepeating(
            &BraveBrowserCommandController::UpdateCommandForAIChat,
            base::Unretained(this)));
  }
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  if (brave_vpn::IsAllowedForContext(browser_->GetProfile())) {
    pref_change_registrar_.Add(
        brave_vpn::prefs::kManagedBraveVPNDisabled,
        base::BindRepeating(
            &BraveBrowserCommandController::UpdateCommandForBraveVPN,
            base::Unretained(this)));
  }
#endif
  bool add_new_profile_enabled = !is_guest_session;
  bool open_guest_profile_enabled = !is_guest_session;
  if (!is_guest_session) {
    if (PrefService* local_state = g_browser_process->local_state()) {
      add_new_profile_enabled =
          local_state->GetBoolean(prefs::kBrowserAddPersonEnabled);
      open_guest_profile_enabled =
          local_state->GetBoolean(prefs::kBrowserGuestModeEnabled);
    }
  }
  UpdateCommandEnabled(IDC_ADD_NEW_PROFILE, add_new_profile_enabled);
  UpdateCommandEnabled(IDC_OPEN_GUEST_PROFILE, open_guest_profile_enabled);
  UpdateCommandEnabled(IDC_COPY_CLEAN_LINK, true);
  UpdateCommandEnabled(IDC_TOGGLE_TAB_MUTE, true);

#if BUILDFLAG(ENABLE_SPEEDREADER)
  if (base::FeatureList::IsEnabled(
          speedreader::features::kSpeedreaderFeature)) {
    UpdateCommandEnabled(IDC_SPEEDREADER_ICON_ONCLICK, true);
  }
#endif

#if BUILDFLAG(ENABLE_COMMANDER)
  UpdateCommandEnabled(IDC_COMMANDER, commander::IsEnabled());
#endif

  UpdateCommandEnabled(IDC_SHOW_APPS_PAGE,
                       !browser_->GetProfile()->IsPrimaryOTRProfile());

  UpdateCommandEnabled(IDC_TOGGLE_VERTICAL_TABS, true);
  UpdateCommandEnabled(IDC_TOGGLE_VERTICAL_TABS_WINDOW_TITLE, true);
  UpdateCommandEnabled(IDC_TOGGLE_VERTICAL_TABS_EXPANDED, true);

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  UpdateCommandEnabled(IDC_CONFIGURE_BRAVE_NEWS,
                       !browser_->GetProfile()->IsOffTheRecord() &&
                           !browser_->GetProfile()->GetPrefs()->GetBoolean(
                               brave_news::prefs::kBraveNewsDisabledByPolicy));
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

  UpdateCommandEnabled(
      IDC_CONFIGURE_SHORTCUTS,
      base::FeatureList::IsEnabled(commands::features::kBraveCommands));

#if BUILDFLAG(ENABLE_BRAVE_TALK)
  UpdateCommandEnabled(IDC_SHOW_BRAVE_TALK,
                       !browser_->GetProfile()->GetPrefs()->GetBoolean(
                           brave_talk::prefs::kDisabledByPolicy));
#endif
  UpdateCommandEnabled(IDC_TOGGLE_SHIELDS, true);
  UpdateCommandEnabled(IDC_TOGGLE_JAVASCRIPT, true);
  UpdateCommandForBlockElements();
  for (const int id : {IDC_SCREENSHOT_SELECTED_AREA,
                       IDC_SCREENSHOT_VISIBLE_AREA, IDC_SCREENSHOT_FULL_PAGE}) {
    UpdateCommandEnabled(id, IsCommandEnabled(IDC_SHARING_HUB_SCREENSHOT));
  }

  UpdateCommandEnabled(IDC_CLOSE_DUPLICATE_TABS,
                       brave::HasDuplicatesOfActiveTab(&*browser_));
  UpdateCommandEnabled(IDC_CLOSE_ALL_DUPLICATE_TABS,
                       brave::HasAnyDuplicateTabs(&*browser_));
  UpdateCommandEnabled(IDC_WINDOW_ADD_ALL_TABS_TO_NEW_GROUP, true);

  UpdateCommandEnabled(IDC_SCROLL_TAB_TO_TOP, true);
  UpdateCommandEnabled(IDC_SCROLL_TAB_TO_BOTTOM, true);

  UpdateCommandEnabled(IDC_BRAVE_SEND_TAB_TO_SELF, true);

  UpdateCommandsForTabs();
  UpdateCommandsForAudio();
  UpdateCommandsForSend();
  UpdateCommandsForPin();

  UpdateCommandEnabled(IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY, true);
  UpdateCommandEnabled(IDC_EXPORT_ALL_BOOKMARKS, true);

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  UpdateCommandEnabled(
      IDC_SHOW_EMAIL_ALIASES,
      email_aliases::features::IsEmailAliasesEnabled() &&
          email_aliases::EmailAliasesServiceFactory::GetServiceForProfile(
              browser_->GetProfile()));
#endif

#if BUILDFLAG(ENABLE_CONTAINERS)
  auto* containers_service =
      ContainersServiceFactory::GetForProfile(browser_->GetProfile());

  const bool enable_containers_commands =
      containers_service && containers_service->ShouldShowContainerControls();

  UpdateCommandEnabled(IDC_NEW_TEMPORARY_CONTAINER, enable_containers_commands);

  const size_t container_count =
      enable_containers_commands ? containers_service->GetContainers().size()
                                 : 0;

  for (int id = IDC_NEW_TAB_IN_CONTAINER_1; id <= IDC_NEW_TAB_IN_CONTAINER_9;
       ++id) {
    const int index = id - IDC_NEW_TAB_IN_CONTAINER_1;
    UpdateCommandEnabled(id, index < static_cast<int>(container_count));
  }
#endif

  if (browser_->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL) {
    // Delete these when upstream enables by default.
    UpdateCommandEnabled(IDC_READING_LIST_MENU_ADD_TAB, true);
    UpdateCommandEnabled(IDC_READING_LIST_MENU_SHOW_UI, true);
  }

  UpdateCommandEnabled(IDC_FORCE_PASTE, true);

  UpdateCommandForFocusMode();

  UpdateCommandEnabled(
      IDC_OPEN_LITTLE_BRAVE_IN_BRAVE,
      little_brave::IsLittleBrowser(base::to_address(browser_)));
}

void BraveBrowserCommandController::UpdateCommandsForFullscreenMode() {
  BrowserCommandController::UpdateCommandsForFullscreenMode();

#if BUILDFLAG(IS_MAC)
  // A vertical tab toggle requested while fullscreen is applied once the
  // window leaves fullscreen. Post it so that the tab strip switch doesn't
  // run in the middle of the fullscreen state change notifications.
  if (pending_vertical_tabs_enabled_ && window() && !window()->IsFullscreen()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            &BraveBrowserCommandController::ApplyPendingVerticalTabsToggle,
            weak_factory_.GetWeakPtr()));
  }
#endif
}

#if BUILDFLAG(IS_MAC)
void BraveBrowserCommandController::ToggleVerticalTabsWhileFullscreen() {
  // On macOS, vertical tabs can't be switched while the window is fullscreen:
  // immersive fullscreen (enabled by default) isn't compatible with switching
  // the tab strip mode in place, and the switch crashes. See the comments in
  // WindowFeatureController::UsesImmersiveFullscreenMode() for more detail.
  // Like upstream Chrome does for its own vertical tabs, remember the request,
  // apply it when the window leaves fullscreen, and tell the user so with a
  // toast that also offers to exit fullscreen.
  // Nothing shows the pending switch once the toast is gone (the tab strip and
  // the settings toggle keep showing the current mode), so toggling again
  // repeats the request instead of cancelling it.
  const bool target =
      !browser_->GetProfile()->GetOriginalProfile()->GetPrefs()->GetBoolean(
          prefs::kBraveVerticalTabsEnabled);
  pending_vertical_tabs_enabled_ = target;
  if (auto* toast_controller = ToastController::From(&*browser_)) {
    toast_controller->MaybeShowToast(
        ToastParams(target ? ToastId::kTabStripSwitchDelayedVertical
                           : ToastId::kTabStripSwitchDelayedHorizontal));
  }
}

void BraveBrowserCommandController::ApplyPendingVerticalTabsToggle() {
  if (!pending_vertical_tabs_enabled_ || !window() ||
      window()->IsFullscreen()) {
    return;
  }

  const bool target = *pending_vertical_tabs_enabled_;
  pending_vertical_tabs_enabled_.reset();
  if (browser_->GetProfile()->GetOriginalProfile()->GetPrefs()->GetBoolean(
          prefs::kBraveVerticalTabsEnabled) != target) {
    ToggleVerticalTabStrip();
  }
}
#endif  // BUILDFLAG(IS_MAC)

void BraveBrowserCommandController::ToggleVerticalTabStrip() {
  brave::ToggleVerticalTabStrip(&*browser_);
  if (auto* browser_view =
          BraveBrowserView::GetBrowserViewForBrowser(&*browser_)) {
    browser_view->InvalidateLayout();
  }
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
void BraveBrowserCommandController::UpdateCommandForBraveRewards() {
  UpdateCommandEnabled(
      IDC_SHOW_BRAVE_REWARDS,
      brave_rewards::IsSupported(browser_->GetProfile()->GetPrefs()));
}
#endif

void BraveBrowserCommandController::UpdateCommandForWebcompatReporter() {
  UpdateCommandEnabled(IDC_SHOW_BRAVE_WEBCOMPAT_REPORTER, true);
}

#if BUILDFLAG(ENABLE_TOR)
void BraveBrowserCommandController::UpdateCommandForTor() {
  // Enable new tor connection only for tor profile.
  UpdateCommandEnabled(IDC_NEW_TOR_CONNECTION_FOR_SITE,
                       browser_->GetProfile()->IsTor());
  UpdateCommandEnabled(
      IDC_NEW_OFFTHERECORD_WINDOW_TOR,
      !TorProfileServiceFactory::IsTorDisabled(browser_->GetProfile()));
}
#endif

void BraveBrowserCommandController::UpdateCommandForSidebar() {
  if (sidebar::CanUseSidebar(&*browser_)) {
    UpdateCommandEnabled(IDC_SIDEBAR_SHOW_OPTION_MENU, true);
    UpdateCommandEnabled(IDC_SIDEBAR_TOGGLE_POSITION, true);
    UpdateCommandEnabled(IDC_TOGGLE_SIDEBAR, true);
    UpdateCommandEnabled(IDC_TOGGLE_BOOKMARKS_SIDE_PANEL, true);
    UpdateCommandEnabled(IDC_TOGGLE_READING_LIST_SIDE_PANEL, true);
#if BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
    UpdateCommandEnabled(
        IDC_TOGGLE_PLAYLIST_SIDE_PANEL,
        playlist::IsPlaylistAllowed(browser_->GetProfile()->GetPrefs()));
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    // The Brave News side panel is only shown when the sidebar feature is on
    // and the user has opted into Brave News.
    UpdateCommandEnabled(
        IDC_TOGGLE_BRAVE_NEWS_SIDE_PANEL,
        base::FeatureList::IsEnabled(brave_news::features::kBraveNewsSidebar) &&
            brave_news::IsEnabled(browser_->GetProfile()->GetPrefs()));
#endif
  }
}

#if BUILDFLAG(ENABLE_AI_CHAT)
void BraveBrowserCommandController::UpdateCommandForAIChat() {
  // AI Chat command implementation needs sidebar
  bool allowed_for_context =
      ai_chat::IsAllowedForContext(browser_->GetProfile());
  UpdateCommandEnabled(IDC_TOGGLE_AI_CHAT, sidebar::CanUseSidebar(&*browser_) &&
                                               allowed_for_context);
  UpdateCommandEnabled(
      IDC_OPEN_FULL_PAGE_CHAT,
      ai_chat::features::IsAIChatHistoryEnabled() && allowed_for_context);
}
#endif

void BraveBrowserCommandController::UpdateCommandForBraveVPN() {
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  if (!brave_vpn::IsBraveVPNEnabled(browser_->GetProfile())) {
    UpdateCommandEnabled(IDC_SHOW_BRAVE_VPN_PANEL, false);
    UpdateCommandEnabled(IDC_BRAVE_VPN_MENU, false);
    UpdateCommandEnabled(IDC_TOGGLE_BRAVE_VPN_TOOLBAR_BUTTON, false);
    UpdateCommandEnabled(IDC_SEND_BRAVE_VPN_FEEDBACK, false);
    UpdateCommandEnabled(IDC_ABOUT_BRAVE_VPN, false);
    UpdateCommandEnabled(IDC_MANAGE_BRAVE_VPN_PLAN, false);
    UpdateCommandEnabled(IDC_TOGGLE_BRAVE_VPN, false);
#if BUILDFLAG(IS_WIN)
    UpdateCommandEnabled(IDC_TOGGLE_BRAVE_VPN_TRAY_ICON, false);
#endif
    return;
  }
  UpdateCommandEnabled(IDC_SHOW_BRAVE_VPN_PANEL, true);
  UpdateCommandEnabled(IDC_TOGGLE_BRAVE_VPN_TOOLBAR_BUTTON, true);
#if BUILDFLAG(IS_WIN)
  UpdateCommandEnabled(IDC_TOGGLE_BRAVE_VPN_TRAY_ICON, true);
#endif
  UpdateCommandEnabled(IDC_SEND_BRAVE_VPN_FEEDBACK, true);
  UpdateCommandEnabled(IDC_ABOUT_BRAVE_VPN, true);
  UpdateCommandEnabled(IDC_MANAGE_BRAVE_VPN_PLAN, true);

  if (auto* vpn_service = brave_vpn::BraveVpnServiceFactory::GetForProfile(
          browser_->GetProfile())) {
    // Only show vpn sub menu for purchased user.
    UpdateCommandEnabled(IDC_BRAVE_VPN_MENU, vpn_service->IsPurchased());
    UpdateCommandEnabled(IDC_TOGGLE_BRAVE_VPN, vpn_service->IsPurchased());
  }
#endif
}

void BraveBrowserCommandController::UpdateCommandForPlaylist() {
#if BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
  if (playlist::IsPlaylistAllowed(browser_->GetProfile()->GetPrefs())) {
    UpdateCommandEnabled(
        IDC_SHOW_PLAYLIST_BUBBLE,
        browser_->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL &&
            playlist::PlaylistServiceFactory::GetForBrowserContext(
                browser_->GetProfile()));
  }
#endif
}

void BraveBrowserCommandController::UpdateCommandForWaybackMachine() {
#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
  UpdateCommandEnabled(IDC_SHOW_WAYBACK_MACHINE_BUBBLE, true);
#endif
}

void BraveBrowserCommandController::ExecuteScreenshotCapture(int id) {
  auto* controller = screenshot::ScreenshotController::From(&*browser_);
  auto* web_contents = browser_->tab_strip_model()->GetActiveWebContents();
  // Nothing to capture, or a capture is already in progress.
  if (!controller || !web_contents ||
      !controller->CanCapture(web_contents).has_value()) {
    return;
  }

  switch (id) {
    case IDC_SCREENSHOT_SELECTED_AREA:
      controller->CaptureSelectedArea(web_contents, base::DoNothing());
      break;
    case IDC_SCREENSHOT_VISIBLE_AREA:
      controller->CaptureVisibleArea(web_contents, base::DoNothing());
      break;
    case IDC_SCREENSHOT_FULL_PAGE:
      controller->CaptureFullPage(web_contents, base::DoNothing());
      break;
    default:
      NOTREACHED();
  }
}

void BraveBrowserCommandController::UpdateCommandsForAudio() {
  UpdateCommandEnabled(IDC_WINDOW_MUTE_ALL_TABS,
                       brave::CanMuteAllTabs(&*browser_, false));
  UpdateCommandEnabled(IDC_WINDOW_MUTE_OTHER_TABS,
                       brave::CanMuteAllTabs(&*browser_, true));
  UpdateCommandEnabled(IDC_WINDOW_UNMUTE_ALL_TABS,
                       brave::CanUnmuteAllTabs(&*browser_));
}

void BraveBrowserCommandController::UpdateCommandsForTabs() {
  UpdateCommandEnabled(IDC_GROUP_TABS_ON_CURRENT_ORIGIN, true);
  UpdateCommandEnabled(IDC_MOVE_GROUP_TO_NEW_WINDOW, true);

  bool is_in_group = brave::IsInGroup(&*browser_);
  bool has_ungrouped_tabs = brave::HasUngroupedTabs(&*browser_);
  UpdateCommandEnabled(IDC_WINDOW_GROUP_UNGROUPED_TABS, has_ungrouped_tabs);
  UpdateCommandEnabled(IDC_WINDOW_UNGROUP_GROUP, is_in_group);
  UpdateCommandEnabled(IDC_WINDOW_REMOVE_TAB_FROM_GROUP, is_in_group);
  UpdateCommandEnabled(IDC_WINDOW_NAME_GROUP, is_in_group);
  UpdateCommandEnabled(IDC_WINDOW_NEW_TAB_IN_GROUP, is_in_group);
  UpdateCommandEnabled(IDC_WINDOW_UNGROUP_ALL_TABS,
                       brave::CanUngroupAllTabs(&*browser_));
  UpdateCommandEnabled(IDC_WINDOW_TOGGLE_GROUP_EXPANDED, is_in_group);
  UpdateCommandEnabled(IDC_WINDOW_CLOSE_UNGROUPED_TABS, has_ungrouped_tabs);
  UpdateCommandEnabled(IDC_WINDOW_CLOSE_TABS_NOT_IN_CURRENT_GROUP, is_in_group);
  UpdateCommandEnabled(IDC_WINDOW_CLOSE_GROUP, is_in_group);

  UpdateCommandEnabled(IDC_WINDOW_BRING_ALL_TABS,
                       brave::CanBringAllTabs(&*browser_));
}

void BraveBrowserCommandController::UpdateCommandsForSend() {
  UpdateCommandEnabled(
      IDC_BRAVE_SEND_TAB_TO_SELF,
      send_tab_to_self::ShouldDisplayEntryPoint(
          browser_->tab_strip_model()->GetActiveWebContents()));
}

void BraveBrowserCommandController::UpdateCommandsForPin() {
  UpdateCommandEnabled(IDC_WINDOW_CLOSE_UNPINNED_TABS,
                       brave::CanCloseUnpinnedTabs(&*browser_));
}

void BraveBrowserCommandController::UpdateCommandForBlockElements() {
  auto* contents = browser_->tab_strip_model()->GetActiveWebContents();
  const bool enabled =
      base::FeatureList::IsEnabled(
          brave_shields::features::kBraveShieldsElementPicker) &&
      contents && contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS();
  UpdateCommandEnabled(IDC_BLOCK_ELEMENTS, enabled);
}

void BraveBrowserCommandController::UpdateCommandForFocusMode() {
  UpdateCommandEnabled(IDC_TOGGLE_FOCUS_MODE,
                       BrowserSupportsFocusMode(base::to_address(browser_)));
}

void BraveBrowserCommandController::UpdateCommandForSplitView() {
  UpdateCommandEnabled(
      IDC_NEW_SPLIT_VIEW,
      brave::CanOpenNewSplitTabsWithSideBySide(base::to_address(browser_)));
  UpdateCommandEnabled(IDC_TILE_TABS, brave::CanSplitTabsWithSideBySide(
                                          base::to_address(browser_)));

  const bool is_split_tabs = brave::IsSplitTabs(base::to_address(browser_));
  for (auto command_enabled_when_tab_is_split :
       {IDC_BREAK_TILE, IDC_SWAP_SPLIT_VIEW}) {
    UpdateCommandEnabled(command_enabled_when_tab_is_split, is_split_tabs);
  }
}

void BraveBrowserCommandController::UpdateCommandForBraveSync() {
  UpdateCommandEnabled(IDC_SHOW_BRAVE_SYNC, true);
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
void BraveBrowserCommandController::UpdateCommandForBraveWallet() {
  const bool allowed =
      brave_wallet::IsAllowed(browser_->GetProfile()->GetPrefs());
  UpdateCommandEnabled(IDC_SHOW_BRAVE_WALLET, allowed);
  UpdateCommandEnabled(IDC_SHOW_BRAVE_WALLET_PANEL, allowed);
  UpdateCommandEnabled(IDC_CLOSE_BRAVE_WALLET_PANEL, allowed);
}
#endif

bool BraveBrowserCommandController::ExecuteBraveCommandWithDisposition(
    int id,
    ui::mojom::WindowOpenDisposition disposition,
    std::optional<actions::ActionInvocationContext> context,
    base::TimeTicks time_stamp) {
  if (!SupportsCommand(id) || !IsCommandEnabled(id)) {
    return false;
  }

  if (browser_->tab_strip_model()->active_index() == TabStripModel::kNoTab) {
    return true;
  }

  DCHECK(IsCommandEnabled(id)) << "Invalid/disabled command " << id;

  switch (id) {
    case IDC_NEW_WINDOW:
      // Use chromium's action for non-Tor profiles.
      if (!browser_->GetProfile()->IsTor()) {
        return BrowserCommandController::
            ExecuteCommandWithDispositionAndContext(
                id, disposition, std::move(context), time_stamp);
      }
      NewEmptyWindow(browser_->GetProfile()->GetOriginalProfile());
      break;
    case IDC_NEW_INCOGNITO_WINDOW:
      // Use chromium's action for non-Tor profiles.
      if (!browser_->GetProfile()->IsTor()) {
        return BrowserCommandController::
            ExecuteCommandWithDispositionAndContext(
                id, disposition, std::move(context), time_stamp);
      }
      NewIncognitoWindow(browser_->GetProfile()->GetOriginalProfile());
      break;
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
    case IDC_SHOW_BRAVE_REWARDS:
      brave::ShowBraveRewards(&*browser_);
      break;
#endif
    case IDC_SHOW_BRAVE_WEBCOMPAT_REPORTER:
      brave::ShowWebcompatReporter(&*browser_);
      break;
#if BUILDFLAG(ENABLE_TOR)
    case IDC_NEW_OFFTHERECORD_WINDOW_TOR:
      brave::NewOffTheRecordWindowTor(&*browser_);
      break;
    case IDC_NEW_TOR_CONNECTION_FOR_SITE:
      brave::NewTorConnectionForSite(&*browser_);
      break;
#endif
    case IDC_SHOW_BRAVE_SYNC:
      brave::ShowSync(&*browser_);
      break;
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case IDC_SHOW_BRAVE_WALLET:
      brave::ShowBraveWallet(&*browser_);
      break;
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
    case IDC_TOGGLE_AI_CHAT:
      brave::ToggleAIChat(&*browser_);
      break;
    case IDC_OPEN_FULL_PAGE_CHAT:
      brave::ShowFullpageChat(&*browser_);
      break;
#endif
    case IDC_SPEEDREADER_ICON_ONCLICK:
      brave::MaybeDistillAndShowSpeedreaderBubble(&*browser_);
      break;
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case IDC_SHOW_BRAVE_WALLET_PANEL:
      brave::ShowWalletBubble(&*browser_);
      break;
    case IDC_CLOSE_BRAVE_WALLET_PANEL:
      brave::CloseWalletBubble(&*browser_);
      break;
#endif
    case IDC_SHOW_BRAVE_VPN_PANEL:
      brave::ShowBraveVPNBubble(&*browser_);
      break;
    case IDC_TOGGLE_BRAVE_VPN_TRAY_ICON:
      brave::ToggleBraveVPNTrayIcon();
      break;
    case IDC_TOGGLE_BRAVE_VPN_TOOLBAR_BUTTON:
      brave::ToggleBraveVPNButton(&*browser_);
      break;
    case IDC_SEND_BRAVE_VPN_FEEDBACK:
    case IDC_ABOUT_BRAVE_VPN:
    case IDC_MANAGE_BRAVE_VPN_PLAN:
      brave::OpenBraveVPNUrls(&*browser_, id);
      break;
    case IDC_SIDEBAR_TOGGLE_POSITION:
      brave::ToggleSidebarPosition(&*browser_);
      break;
    case IDC_TOGGLE_SIDEBAR:
      brave::ToggleSidebar(&*browser_);
      break;
    case IDC_TOGGLE_BOOKMARKS_SIDE_PANEL:
      brave::ToggleSidePanel(&*browser_, SidePanelEntryId::kBookmarks);
      break;
    case IDC_TOGGLE_READING_LIST_SIDE_PANEL:
      brave::ToggleSidePanel(&*browser_, SidePanelEntryId::kReadingList);
      break;
    case IDC_TOGGLE_PLAYLIST_SIDE_PANEL:
      brave::ToggleSidePanel(&*browser_, SidePanelEntryId::kPlaylist);
      break;
    case IDC_TOGGLE_BRAVE_NEWS_SIDE_PANEL:
      brave::ToggleSidePanel(&*browser_, SidePanelEntryId::kBraveNews);
      break;
    case IDC_COPY_CLEAN_LINK:
      brave::CopySanitizedURL(
          &*browser_,
          browser_->tab_strip_model()->GetActiveWebContents()->GetVisibleURL());
      break;
    case IDC_TOGGLE_TAB_MUTE:
      brave::ToggleActiveTabAudioMute(&*browser_);
      break;
    case IDC_TOGGLE_VERTICAL_TABS:
      CHECK(!tabs::IsUpstreamVerticalTabsForceEnabled());
#if BUILDFLAG(IS_MAC)
      if (window() && window()->IsFullscreen()) {
        ToggleVerticalTabsWhileFullscreen();
        break;
      }
#endif
      ToggleVerticalTabStrip();
      break;
    case IDC_SHARING_HUB_SCREENSHOT: {
      auto* browser_view =
          BraveBrowserView::GetBrowserViewForBrowser(&*browser_);
      auto* toolbar =
          views::AsViewClass<BraveToolbarView>(browser_view->toolbar());
      if (auto* screenshot_button = toolbar->screenshot_button()) {
        screenshot_button->ShowBubbleAndRevealButtonTemporarily();
      } else {
        chrome::ScreenshotCapture(&*browser_);
      }
      break;
    }
    case IDC_TOGGLE_VERTICAL_TABS_WINDOW_TITLE:
      brave::ToggleWindowTitleVisibilityForVerticalTabs(&*browser_);
      break;
    case IDC_TOGGLE_VERTICAL_TABS_EXPANDED:
      brave::ToggleVerticalTabStripExpanded(&*browser_);
      break;
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    case IDC_CONFIGURE_BRAVE_NEWS:
      brave::ShowBraveNewsConfigure(&*browser_);
      break;
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)
    case IDC_CONFIGURE_SHORTCUTS:
      brave::ShowShortcutsPage(&*browser_);
      break;
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    case IDC_SHOW_BRAVE_TALK:
      brave::ShowBraveTalk(&*browser_);
      break;
#endif
    case IDC_TOGGLE_SHIELDS:
      brave::ToggleShieldsEnabled(&*browser_);
      break;
    case IDC_TOGGLE_JAVASCRIPT:
      brave::ToggleJavascriptEnabled(&*browser_);
      break;
    case IDC_BLOCK_ELEMENTS:
      brave::LaunchContentPicker(&*browser_);
      break;
    case IDC_SCREENSHOT_SELECTED_AREA:
    case IDC_SCREENSHOT_VISIBLE_AREA:
    case IDC_SCREENSHOT_FULL_PAGE:
      ExecuteScreenshotCapture(id);
      break;
    case IDC_SHOW_PLAYLIST_BUBBLE:
#if BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
      brave::ShowPlaylistBubble(&*browser_);
      break;
#else
      NOTREACHED() << " This command shouldn't be enabled";
#endif
    case IDC_SHOW_WAYBACK_MACHINE_BUBBLE:
#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
      InvokeAction(kActionShowWaybackMachine,
                   BrowserActions::From(&*browser_)->root_action_item());
#endif
      break;
    case IDC_GROUP_TABS_ON_CURRENT_ORIGIN:
      brave::GroupTabsOnCurrentOrigin(&*browser_);
      break;
    case IDC_MOVE_GROUP_TO_NEW_WINDOW:
      brave::MoveGroupToNewWindow(&*browser_);
      break;
    case IDC_CLOSE_DUPLICATE_TABS:
      brave::CloseDuplicatesOfActiveTab(&*browser_);
      break;
    case IDC_CLOSE_ALL_DUPLICATE_TABS:
      brave::CloseAllDuplicateTabs(&*browser_);
      break;
    case IDC_WINDOW_CLOSE_TABS_TO_LEFT:
      brave::CloseTabsToLeft(&*browser_);
      break;
    case IDC_WINDOW_CLOSE_UNPINNED_TABS:
      brave::CloseUnpinnedTabs(&*browser_);
      break;
    case IDC_WINDOW_ADD_ALL_TABS_TO_NEW_GROUP:
      brave::AddAllTabsToNewGroup(&*browser_);
      break;
    case IDC_WINDOW_MUTE_ALL_TABS:
      brave::MuteAllTabs(&*browser_, false);
      break;
    case IDC_WINDOW_MUTE_OTHER_TABS:
      brave::MuteAllTabs(&*browser_, true);
      break;
    case IDC_WINDOW_UNMUTE_ALL_TABS:
      brave::UnmuteAllTabs(&*browser_);
      break;
    case IDC_SCROLL_TAB_TO_TOP:
      brave::ScrollTabToTop(&*browser_);
      break;
    case IDC_SCROLL_TAB_TO_BOTTOM:
      brave::ScrollTabToBottom(&*browser_);
      break;
    case IDC_BRAVE_SEND_TAB_TO_SELF:
      chrome::SendTabToSelf(&*browser_);
      break;
    case IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY:
      brave::ToggleAllBookmarksButtonVisibility(base::to_address(browser_));
      break;
    case IDC_EXPORT_ALL_BOOKMARKS:
      brave::ExportAllBookmarks(&*browser_);
      break;
    case IDC_COMMANDER:
#if BUILDFLAG(ENABLE_COMMANDER)
      brave::ToggleCommander(base::to_address(browser_));
#endif
      break;
    case IDC_SHOW_APPS_PAGE:
      brave::ShowAppsPage(&*browser_);
      break;
#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
    case IDC_SHOW_EMAIL_ALIASES:
      email_aliases::EmailAliasesController::From(&*browser_)
          ->OpenSettingsPage(
              email_aliases::SettingsPageMethod::kAppMenu,
              browser_->tab_strip_model()->GetActiveWebContents());
      break;
#endif
#if BUILDFLAG(ENABLE_CONTAINERS)
    case IDC_NEW_TAB_IN_CONTAINER_1:
    case IDC_NEW_TAB_IN_CONTAINER_2:
    case IDC_NEW_TAB_IN_CONTAINER_3:
    case IDC_NEW_TAB_IN_CONTAINER_4:
    case IDC_NEW_TAB_IN_CONTAINER_5:
    case IDC_NEW_TAB_IN_CONTAINER_6:
    case IDC_NEW_TAB_IN_CONTAINER_7:
    case IDC_NEW_TAB_IN_CONTAINER_8:
    case IDC_NEW_TAB_IN_CONTAINER_9: {
      auto* containers_service =
          ContainersServiceFactory::GetForProfile(browser_->GetProfile());

      if (!containers_service ||
          !containers_service->ShouldShowContainerControls()) {
        break;
      }

      const size_t index = static_cast<size_t>(id - IDC_NEW_TAB_IN_CONTAINER_1);
      auto containers = containers_service->GetContainers();

      if (index >= containers.size()) {
        break;
      }

      brave::OpenUrlInContainer(base::to_address(browser_),
                                chrome::GetNewTabURL(&*browser_),
                                containers[index],
                                /*is_link=*/false);

      break;
    }

    case IDC_NEW_TEMPORARY_CONTAINER:
      brave::CreateTemporaryContainerAndOpenUrl(
          base::to_address(browser_), chrome::GetNewTabURL(&*browser_),
          /*is_link=*/false);
      break;
#endif
    case IDC_WINDOW_GROUP_UNGROUPED_TABS:
      brave::GroupUngroupedTabs(&*browser_);
      break;
    case IDC_WINDOW_UNGROUP_GROUP:
      brave::UngroupCurrentGroup(&*browser_);
      break;
    case IDC_WINDOW_REMOVE_TAB_FROM_GROUP:
      brave::RemoveTabFromGroup(&*browser_);
      break;
    case IDC_WINDOW_UNGROUP_ALL_TABS:
      brave::UngroupAllTabs(&*browser_);
      break;
    case IDC_WINDOW_NAME_GROUP:
      brave::NameGroup(&*browser_);
      break;
    case IDC_WINDOW_NEW_TAB_IN_GROUP:
      brave::NewTabInGroup(&*browser_);
      break;
    case IDC_WINDOW_TOGGLE_GROUP_EXPANDED:
      brave::ToggleGroupExpanded(&*browser_);
      break;
    case IDC_WINDOW_CLOSE_UNGROUPED_TABS:
      brave::CloseUngroupedTabs(&*browser_);
      break;
    case IDC_WINDOW_CLOSE_TABS_NOT_IN_CURRENT_GROUP:
      brave::CloseTabsNotInCurrentGroup(&*browser_);
      break;
    case IDC_WINDOW_CLOSE_GROUP:
      brave::CloseGroup(&*browser_);
      break;
    case IDC_WINDOW_BRING_ALL_TABS:
      brave::BringAllTabs(&*browser_);
      break;
    case IDC_NEW_SPLIT_VIEW: {
      chrome::NewSplitTab(base::to_address(browser_),
                          split_tabs::SplitTabLayout::kSideBySide,
                          split_tabs::SplitTabCreatedSource::kToolbarButton);
      break;
    }
    case IDC_TILE_TABS: {
      brave::SplitTabsWithSideBySide(
          base::to_address(browser_),
          split_tabs::SplitTabCreatedSource::kToolbarButton);
      break;
    }
    case IDC_BREAK_TILE: {
      brave::RemoveSplitWithSideBySide(base::to_address(browser_));
      break;
    }
    case IDC_SWAP_SPLIT_VIEW: {
      brave::SwapTabsInSplitWithSideBySide(base::to_address(browser_));
      break;
    }
    case IDC_FORCE_PASTE: {
      brave::ForcePasteInBrowser(base::to_address(browser_));
      break;
    }
    case IDC_TOGGLE_FOCUS_MODE:
      brave::ToggleFocusMode(base::to_address(browser_));
      break;
    case IDC_OPEN_LITTLE_BRAVE_IN_BRAVE:
      little_brave::PromoteToNormalWindow(base::to_address(browser_));
      break;
    case IDC_CYCLE_TO_NEXT_TAB:
      base::RecordAction(base::UserMetricsAction("Accel_CycleToNextTab"));
      static_cast<BraveTabStripModel*>(browser_->tab_strip_model())
          ->CycleToNextMRUTab(TabStripUserGestureDetails(
              TabStripUserGestureDetails::GestureType::kKeyboard, time_stamp));
      break;
    case IDC_CYCLE_TO_PREV_TAB:
      base::RecordAction(base::UserMetricsAction("Accel_CycleToPrevTab"));
      static_cast<BraveTabStripModel*>(browser_->tab_strip_model())
          ->CycleToPreviousMRUTab(TabStripUserGestureDetails(
              TabStripUserGestureDetails::GestureType::kKeyboard, time_stamp));
      break;
    default:
      LOG(WARNING) << "Received Unimplemented Command: " << id;
      break;
  }

  return true;
}

#if BUILDFLAG(ENABLE_BRAVE_VPN)
void BraveBrowserCommandController::OnPurchasedStateChanged(
    brave_vpn::mojom::PurchasedState state,
    const std::optional<std::string>& description) {
  UpdateCommandForBraveVPN();
}
#endif

}  // namespace chrome
