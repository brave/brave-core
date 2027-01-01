// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/cosmetic_filters/cosmetic_filters_tab_helper.h"

#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/grit/brave_generated_resources.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"

#if !BUILDFLAG(IS_ANDROID)
#include "base/feature_list.h"
#include "brave/browser/brave_shields/brave_shields_tab_helper.h"
#include "brave/browser/ui/brave_pages.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"  // nogncheck
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/color/color_provider.h"
#else
#include "brave/browser/android/cosmetic_filters/cosmetic_filters_utils.h"
#include "chrome/browser/flags/android/chrome_session_state.h"
#endif  // !BUILDFLAG(IS_ANDROID)

namespace cosmetic_filters {

namespace {

bool IsValidFilterText(std::string_view selector) {
  if (!base::IsStringUTF8(selector)) {
    return false;
  }

  // The rules are parsed by adblock-rust via lines() method.
  // The method checks a newline byte (the 0xA byte) or CRLF (0xD, 0xA bytes).
  // https://doc.rust-lang.org/stable/std/io/trait.BufRead.html#method.lines
  if (selector.contains('\n')) {
    return false;
  }

  // Custom filters are loaded with full scriptlet permissions, so the picker
  // must never be able to save a scriptlet rule.
  if (base::TrimWhitespaceASCII(selector, base::TRIM_LEADING)
          .starts_with("+js(")) {
    return false;
  }

  return true;
}
}  // namespace

// static
void CosmeticFiltersTabHelper::LaunchContentPicker(
    content::WebContents* web_contents) {
  CosmeticFiltersTabHelper::CreateForWebContents(web_contents);
  if (auto* main_rfh = web_contents->GetPrimaryMainFrame()) {
    mojo::AssociatedRemote<mojom::CosmeticFiltersAgent> cosmetic_filter_agent;
    main_rfh->GetRemoteAssociatedInterfaces()->GetInterface(
        &cosmetic_filter_agent);
    cosmetic_filter_agent->LaunchContentPicker();
  }
}

// static
void CosmeticFiltersTabHelper::BindCosmeticFiltersHandler(
    content::RenderFrameHost* rfh,
    mojo::PendingAssociatedReceiver<mojom::CosmeticFiltersHandler> receiver) {
  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  if (!web_contents) {
    return;
  }
  CosmeticFiltersTabHelper::CreateForWebContents(web_contents);
  if (auto* tab_helper =
          CosmeticFiltersTabHelper::FromWebContents(web_contents)) {
    tab_helper->receivers_.Bind(rfh, std::move(receiver));
  }
}

// static
void CosmeticFiltersTabHelper::BindElementPickerCardHandler(
    content::RenderFrameHost* rfh,
    mojo::PendingReceiver<mojom::ElementPickerCardHandler> receiver) {
  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  if (!web_contents) {
    return;
  }
  auto* tab_helper = CosmeticFiltersTabHelper::FromWebContents(web_contents);
  // Only the card this tab helper put in the page may bind. Anything else
  // reaching the card's host is not a picker we launched.
  if (!tab_helper ||
      rfh->GetFrameTreeNodeId() != tab_helper->card_frame_tree_node_id_) {
    return;
  }
  tab_helper->card_receiver_.reset();
  tab_helper->card_receiver_.Bind(std::move(receiver));
}

void CosmeticFiltersTabHelper::AttachElementPickerCard(
    const blink::LocalFrameToken& frame_token) {
  auto& sender_rfh = receivers_.CurrentTargetFrame();
  // The picker runs in the primary main frame only.
  if (&sender_rfh != GetWebContents().GetPrimaryMainFrame()) {
    receivers_.ReportBadMessage("Element picker is not in the primary frame");
    return;
  }
  auto* card_rfh = content::RenderFrameHost::FromFrameToken(
      content::GlobalRenderFrameHostToken(sender_rfh.GetProcess()->GetID(),
                                          frame_token));
  if (!card_rfh || card_rfh->GetParent() != &sender_rfh) {
    receivers_.ReportBadMessage("Element picker card frame is not a child");
    return;
  }

  card_frame_tree_node_id_ = card_rfh->GetFrameTreeNodeId();
  picker_page_agent_id_ = sender_rfh.GetGlobalId();

  // The card document is only reachable from here: content/ blocks every
  // renderer initiated navigation to `chrome-untrusted://`.
  content::NavigationController::LoadURLParams params{GURL(kElementPickerURL)};
  params.frame_tree_node_id = card_frame_tree_node_id_;
  params.transition_type = ui::PAGE_TRANSITION_AUTO_SUBFRAME;
  GetWebContents().GetController().LoadURLWithParams(params);
}

void CosmeticFiltersTabHelper::OnTargetSelected(bool is_valid,
                                                const std::string& selector) {
  if (IsFromPickerPageAgent() && card_.is_bound()) {
    card_->OnTargetSelected(is_valid, selector);
  }
}

void CosmeticFiltersTabHelper::SetCardMinimized(bool minimized) {
  if (IsFromPickerPageAgent() && card_.is_bound()) {
    card_->SetMinimized(minimized);
  }
}

void CosmeticFiltersTabHelper::SetCardPortraitOrientation(bool portrait) {
  if (!IsFromPickerPageAgent()) {
    return;
  }
  // Remembered so a card that binds later still gets the current orientation,
  // see `Init()`.
  card_portrait_ = portrait;
  if (card_.is_bound()) {
    card_->SetPortraitOrientation(portrait);
  }
}

void CosmeticFiltersTabHelper::CloseElementPicker() {
  // The page agent has already torn itself down, so there is nothing to tell
  // it; just drop the card.
  if (IsFromPickerPageAgent()) {
    ClosePicker();
  }
}

void CosmeticFiltersTabHelper::Init(
    mojo::PendingRemote<mojom::ElementPickerCard> card,
    InitCallback callback) {
  card_.reset();
  card_.Bind(std::move(card));

  auto localization_data = mojom::ElementPickerLocalization::New(
      base::UTF16ToUTF8(l10n_util::GetStringUTF16(
          IDS_BRAVE_ELEMENT_PICKER_CREATE_BTN_ENABLED_LABEL)),
      base::UTF16ToUTF8(l10n_util::GetStringUTF16(
          IDS_BRAVE_ELEMENT_PICKER_CREATE_BTN_DISABLED_LABEL)),
      base::UTF16ToUTF8(
          l10n_util::GetStringUTF16(IDS_BRAVE_ELEMENT_PICKER_MANAGE_BTN_LABEL)),
      base::UTF16ToUTF8(l10n_util::GetStringUTF16(
          IDS_BRAVE_ELEMENT_PICKER_SHOW_RULES_BTN_LABEL)),
      base::UTF16ToUTF8(l10n_util::GetStringUTF16(
          IDS_BRAVE_ELEMENT_PICKER_HIDE_RULES_BTN_LABEL)),
      base::UTF16ToUTF8(
          l10n_util::GetStringUTF16(IDS_BRAVE_ELEMENT_PICKER_QUIT_BTN_LABEL)));

  constexpr bool kIsMobile =
#if BUILDFLAG(IS_ANDROID)
      true;
#else   // BUILDFLAG(IS_ANDROID)
      false;
#endif  // BUILDFLAG(IS_ANDROID)

  std::move(callback).Run(kIsMobile, card_portrait_,
                          std::move(localization_data));
}

void CosmeticFiltersTabHelper::GetThemeInfo(GetThemeInfoCallback callback) {
#if !BUILDFLAG(IS_ANDROID)
  auto& color_provider = GetWebContents().GetColorProvider();
  std::move(callback).Run(
      GetWebContents().GetColorMode() == ui::ColorProviderKey::ColorMode::kDark,
      color_provider.GetColor(kColorSidePanelBadgeBackground));
#else   // !BUILDFLAG(IS_ANDROID)
  const auto dark_mode_state = chrome::android::GetDarkModeState();
  std::move(callback).Run(
      dark_mode_state == chrome::android::DarkModeState::kDarkModeSystem ||
          dark_mode_state == chrome::android::DarkModeState::kDarkModeApp,
      GetThemeBackgroundColor());
#endif  // !BUILDFLAG(IS_ANDROID)
}

void CosmeticFiltersTabHelper::SetSelectorSpecificity(uint32_t specificity) {
  if (auto agent = GetPageAgent()) {
    agent->SetSelectorSpecificity(specificity);
  }
}

void CosmeticFiltersTabHelper::PreviewSelector(const std::string& selector) {
  if (auto agent = GetPageAgent()) {
    agent->PreviewSelector(selector);
  }
}

void CosmeticFiltersTabHelper::CreateFilter(const std::string& selector) {
  // `selector` doesn't have a host, because we don't trust a renderer process.
  // Instead, we calculate and add the host explicitly here. The host comes
  // from the page being picked on, not from the card, which is same for every
  // site.
  auto* main_rfh = GetWebContents().GetPrimaryMainFrame();
  if (!main_rfh || main_rfh->GetGlobalId() != picker_page_agent_id_) {
    return;
  }
  if (!IsValidFilterText(selector)) {
    return;
  }
  const auto host = main_rfh->GetLastCommittedOrigin().host();
  g_brave_browser_process->ad_block_service()->AddUserCosmeticFilter(
      host + "##" + selector);

  if (auto agent = GetPageAgent()) {
    agent->HideSelectorAndQuit(selector);
  }
  ClosePicker();
}

void CosmeticFiltersTabHelper::ManageCustomFilters() {
#if !BUILDFLAG(IS_ANDROID)
  auto* tab_interface =
      tabs::TabInterface::MaybeGetFromContents(&GetWebContents());
  if (!tab_interface) {
    return;
  }
  auto* browser_window_interface = tab_interface->GetBrowserWindowInterface();
  if (!browser_window_interface) {
    return;
  }
  brave::ShowBraveAdblock(browser_window_interface);
#else   // !BUILDFLAG(IS_ANDROID)
  ShowCustomFilterSettings();
#endif  // !BUILDFLAG(IS_ANDROID)
}

void CosmeticFiltersTabHelper::Quit() {
  if (auto agent = GetPageAgent()) {
    agent->QuitContentPicker();
  }
  ClosePicker();
}

void CosmeticFiltersTabHelper::SetCardSize(bool minimized,
                                           uint32_t width,
                                           uint32_t height) {
  if (auto agent = GetPageAgent()) {
    agent->SetCardFrameSize(minimized, width, height);
  }
}

void CosmeticFiltersTabHelper::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!card_frame_tree_node_id_ ||
      navigation_handle->GetFrameTreeNodeId() != card_frame_tree_node_id_ ||
      !navigation_handle->HasCommitted()) {
    return;
  }
  // A page can navigate its own subframes, including ours. If anything other
  // than the card ends up in that frame, the picker is no longer trustworthy,
  // so tear it down instead of leaving page content where the card was.
  if (navigation_handle->GetURL() != GURL(kElementPickerURL)) {
    Quit();
  }
}

void CosmeticFiltersTabHelper::PrimaryPageChanged(content::Page& page) {
  ClosePicker();
}

bool CosmeticFiltersTabHelper::IsFromPickerPageAgent() {
  // Any frame may bind `CosmeticFiltersHandler`, but only the frame the picker
  // was launched in may drive it.
  return picker_page_agent_id_ &&
         receivers_.CurrentTargetFrame().GetGlobalId() == picker_page_agent_id_;
}

mojo::AssociatedRemote<mojom::CosmeticFiltersAgent>
CosmeticFiltersTabHelper::GetPageAgent() {
  mojo::AssociatedRemote<mojom::CosmeticFiltersAgent> agent;
  auto* rfh = content::RenderFrameHost::FromID(picker_page_agent_id_);
  if (rfh && rfh == GetWebContents().GetPrimaryMainFrame()) {
    rfh->GetRemoteAssociatedInterfaces()->GetInterface(&agent);
  }
  return agent;
}

void CosmeticFiltersTabHelper::ClosePicker() {
  card_receiver_.reset();
  card_.reset();
  card_frame_tree_node_id_ = content::FrameTreeNodeId();
  picker_page_agent_id_ = content::GlobalRenderFrameHostId();
  card_portrait_ = false;
}

CosmeticFiltersTabHelper::CosmeticFiltersTabHelper(
    content::WebContents* web_contents)
    : content::WebContentsUserData<CosmeticFiltersTabHelper>(*web_contents),
      content::WebContentsObserver(web_contents),
      receivers_(web_contents, this) {}

CosmeticFiltersTabHelper::~CosmeticFiltersTabHelper() = default;

WEB_CONTENTS_USER_DATA_KEY_IMPL(CosmeticFiltersTabHelper);
}  // namespace cosmetic_filters

#if !BUILDFLAG(IS_ANDROID)
namespace brave {

void LaunchContentPicker(BrowserWindowInterface* browser) {
  if (!browser) {
    return;
  }

  if (!base::FeatureList::IsEnabled(
          brave_shields::features::kBraveShieldsElementPicker)) {
    return;
  }

  auto* contents = browser->GetTabStripModel()->GetActiveWebContents();
  if (!contents) {
    return;
  }

  // The element picker only works on http(s) pages.
  if (!contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return;
  }

  // Element blocking requires Shields (and ad blocking) to be enabled.
  auto* shields = brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(contents));
  if (!shields || !shields->IsBraveShieldsEnabled() ||
      shields->GetAdBlockMode() == brave_shields::mojom::AdBlockMode::ALLOW) {
    return;
  }

  // Respect the "allow element blocking in private windows" setting.
  if (browser->GetProfile()->IsOffTheRecord() &&
      !shields->GetAllowElementBlockerInPrivateModeEnabled()) {
    return;
  }

  cosmetic_filters::CosmeticFiltersTabHelper::LaunchContentPicker(contents);
}

}  // namespace brave
#endif  // !BUILDFLAG(IS_ANDROID)
