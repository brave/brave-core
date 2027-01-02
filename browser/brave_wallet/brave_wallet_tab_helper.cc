/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"

#include <string>
#include <utility>

#include "brave/browser/brave_wallet/brave_wallet_provider_delegate_impl.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/cardano/cardano_provider_impl.h"
#include "brave/components/brave_wallet/browser/ethereum_provider_impl.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_provider_impl.h"
#include "brave/components/brave_wallet/browser/solana_provider_impl.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "components/tabs/public/tab_interface.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/brave_wallet/wallet_bubble_manager_delegate.h"
#endif

namespace brave_wallet {

namespace {

std::unique_ptr<BraveWalletProviderDelegate> CreateDelegate(
    content::WebContents* web_contents,
    content::GlobalRenderFrameHostId host_id) {
  return std::make_unique<BraveWalletProviderDelegateImpl>(web_contents,
                                                           host_id);
}

}  // namespace

DEFINE_USER_DATA(BraveWalletTabHelper);

// static
BraveWalletTabHelper* BraveWalletTabHelper::From(tabs::TabInterface* tab) {
  return tab ? Get(tab->GetUnownedUserDataHost()) : nullptr;
}

BraveWalletTabHelper::BraveWalletTabHelper(tabs::TabInterface& tab)
    : tabs::ContentsObservingTabFeature(tab),
      scoped_unowned_user_data_(tab.GetUnownedUserDataHost(), *this) {}

BraveWalletTabHelper::~BraveWalletTabHelper() {
#if !BUILDFLAG(IS_ANDROID)
  if (IsShowingBubble()) {
    CloseBubble();
  }
#endif  // !BUILDFLAG(IS_ANDROID)
}

// static
void BraveWalletTabHelper::BindEthereumProvider(
    content::RenderFrameHost* const frame_host,
    mojo::PendingReceiver<mojom::EthereumProvider> receiver) {
  auto* brave_wallet_service = BraveWalletServiceFactory::GetServiceForContext(
      frame_host->GetBrowserContext());
  if (!brave_wallet_service) {
    return;
  }
  auto* host_content_settings_map =
      HostContentSettingsMapFactory::GetForProfile(
          frame_host->GetBrowserContext());
  if (!host_content_settings_map) {
    return;
  }

  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(frame_host);

  auto* prefs = user_prefs::UserPrefs::Get(web_contents->GetBrowserContext());
  if (!prefs) {
    return;
  }

  auto* tab_helper = BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  if (!tab_helper) {
    return;
  }
  url::Origin origin = frame_host->GetLastCommittedOrigin();
  if (!IsValidDappOrigin(origin)) {
    return;
  }

  tab_helper->ethereum_provider_receivers_.Add(
      std::make_unique<EthereumProviderImpl>(
          host_content_settings_map, brave_wallet_service,
          std::make_unique<BraveWalletProviderDelegateImpl>(
              web_contents, frame_host->GetGlobalId()),
          prefs, origin),
      std::move(receiver));
}

// static
void BraveWalletTabHelper::BindSolanaProvider(
    content::RenderFrameHost* const frame_host,
    mojo::PendingReceiver<mojom::SolanaProvider> receiver) {
  auto* brave_wallet_service = BraveWalletServiceFactory::GetServiceForContext(
      frame_host->GetBrowserContext());
  if (!brave_wallet_service) {
    return;
  }
  auto* host_content_settings_map =
      HostContentSettingsMapFactory::GetForProfile(
          frame_host->GetBrowserContext());
  if (!host_content_settings_map) {
    return;
  }
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(frame_host);

  auto* tab_helper = BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  if (!tab_helper) {
    return;
  }

  url::Origin origin = frame_host->GetLastCommittedOrigin();
  if (!IsValidDappOrigin(origin)) {
    return;
  }

  tab_helper->solana_provider_receivers_.Add(
      std::make_unique<SolanaProviderImpl>(
          *host_content_settings_map, brave_wallet_service,
          std::make_unique<BraveWalletProviderDelegateImpl>(
              web_contents, frame_host->GetGlobalId()),
          origin),
      std::move(receiver));
}

// static
void BraveWalletTabHelper::BindCardanoProvider(
    content::RenderFrameHost* const frame_host,
    mojo::PendingReceiver<mojom::CardanoProvider> receiver) {
  if (!IsCardanoDAppSupportEnabled()) {
    return;
  }
  auto* brave_wallet_service = BraveWalletServiceFactory::GetServiceForContext(
      frame_host->GetBrowserContext());
  if (!brave_wallet_service) {
    return;
  }
  auto* host_content_settings_map =
      HostContentSettingsMapFactory::GetForProfile(
          frame_host->GetBrowserContext());
  if (!host_content_settings_map) {
    return;
  }
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(frame_host);

  auto* tab_helper = BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  if (!tab_helper) {
    return;
  }

  url::Origin origin = frame_host->GetLastCommittedOrigin();
  if (!IsValidDappOrigin(origin)) {
    return;
  }

  tab_helper->cardano_provider_receivers_.Add(
      std::make_unique<CardanoProviderImpl>(
          *brave_wallet_service,
          base::BindRepeating(&CreateDelegate, web_contents,
                              frame_host->GetGlobalId()),
          origin),
      std::move(receiver));
}

// static
void BraveWalletTabHelper::BindPolkadotProvider(
    content::RenderFrameHost* const frame_host,
    mojo::PendingReceiver<mojom::PolkadotProvider> receiver) {
  if (!IsPolkadotDAppSupportEnabled()) {
    return;
  }
  auto* brave_wallet_service = BraveWalletServiceFactory::GetServiceForContext(
      frame_host->GetBrowserContext());
  if (!brave_wallet_service) {
    return;
  }
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(frame_host);

  auto* tab_helper = BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents));
  if (!tab_helper) {
    return;
  }

  url::Origin origin = frame_host->GetLastCommittedOrigin();
  if (!IsValidDappOrigin(origin)) {
    return;
  }

  tab_helper->polkadot_provider_receivers_.Add(
      std::make_unique<PolkadotProviderImpl>(
          *brave_wallet_service->keyring_service(),
          *brave_wallet_service->GetPolkadotWalletService(),
          base::BindRepeating(&CreateDelegate, web_contents,
                              frame_host->GetGlobalId()),
          origin),
      std::move(receiver));
}

void BraveWalletTabHelper::OnDiscardContents(
    tabs::TabInterface* tab,
    content::WebContents* old_contents,
    content::WebContents* new_contents) {
  // The providers, connections and bubble belong to the old contents' frames.
#if !BUILDFLAG(IS_ANDROID)
  if (IsShowingBubble()) {
    CloseBubble();
  }
  wallet_bubble_manager_delegate_.reset();
#endif  // !BUILDFLAG(IS_ANDROID)
  ethereum_provider_receivers_.Clear();
  solana_provider_receivers_.Clear();
  cardano_provider_receivers_.Clear();
  polkadot_provider_receivers_.Clear();
  tabs::ContentsObservingTabFeature::OnDiscardContents(tab, old_contents,
                                                       new_contents);
}

#if !BUILDFLAG(IS_ANDROID)
void BraveWalletTabHelper::ShowBubbleImpl(GURL url) {
  // Dapp requests always use the bubble for this PoC. Contextual side panel
  // hosting is limited to the base wallet panel URL (no in-panel navigation).
  wallet_bubble_manager_delegate_ =
      WalletBubbleManagerDelegate::MaybeCreate(web_contents(), url);
  if (!wallet_bubble_manager_delegate_) {
    return;
  }
  if (!tab().IsActivated()) {
    return;
  }
  wallet_bubble_manager_delegate_->ShowBubble();
  if (show_bubble_callback_for_testing_) {
    std::move(show_bubble_callback_for_testing_).Run();
  }
}

void BraveWalletTabHelper::ShowBubble() {
  if (skip_delegate_for_testing_) {
    is_showing_bubble_for_testing_ = true;
    return;
  }

  ShowBubbleImpl(GURL(kBraveUIWalletPanelURL));
}

void BraveWalletTabHelper::ShowApproveWalletBubble() {
  // If the Wallet page is open, then it will try to open the UI.
  // But the user may have already had the panel UI opened.
  // We want to avoid a hiding / showing of the panel in that case.
  if (IsShowingBubble()) {
    return;
  }

  ShowBubbleImpl(GetApproveBubbleURL());
}

void BraveWalletTabHelper::CloseBubble() {
  if (skip_delegate_for_testing_) {
    is_showing_bubble_for_testing_ = false;
    return;
  }
  if (wallet_bubble_manager_delegate_) {
    wallet_bubble_manager_delegate_->CloseBubble();
  }
}

bool BraveWalletTabHelper::IsShowingBubble() {
  if (skip_delegate_for_testing_) {
    return is_showing_bubble_for_testing_;
  }
  return wallet_bubble_manager_delegate_ &&
         wallet_bubble_manager_delegate_->IsShowingBubble();
}

bool BraveWalletTabHelper::IsBubbleClosedForTesting() {
  return wallet_bubble_manager_delegate_ &&
         wallet_bubble_manager_delegate_->IsBubbleClosedForTesting();
}

content::WebContents* BraveWalletTabHelper::GetBubbleWebContentsForTesting() {
  return wallet_bubble_manager_delegate_->GetWebContentsForTesting();
}

views::Widget* BraveWalletTabHelper::GetBubbleWidgetForTesting() {
  return wallet_bubble_manager_delegate_
      ->GetBubbleWidgetForTesting();  // IN-TEST
}

GURL BraveWalletTabHelper::GetApproveBubbleURL() {
  GURL webui_url = GURL(kBraveUIWalletPanelURL);
  GURL::Replacements replacements;
  const std::string ref = "approveTransaction";
  replacements.SetRefStr(ref);
  return webui_url.ReplaceComponents(replacements);
}

#endif  // !BUILDFLAG(IS_ANDROID)

}  // namespace brave_wallet
