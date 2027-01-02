/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_PANEL_WALLET_PANEL_UI_H_
#define BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_PANEL_WALLET_PANEL_UI_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_handler.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_wallet/browser/wallet_handler.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/ledger_bridge.mojom.h"
#include "brave/components/brave_wallet/common/polkadot_bridge.mojom.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_web_ui_controller.h"
#include "chrome/browser/ui/webui/top_chrome/top_chrome_webui_config.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/core/mojom/rewards_page.mojom.h"
#endif

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace brave_wallet {
class PolkadotWalletPanelUIBrowserTest;
}  // namespace brave_wallet

class WalletPanelUI : public TopChromeWebUIController,
                      public brave_wallet::mojom::LedgerBridgeService,
                      public brave_wallet::mojom::PanelHandlerFactory {
 public:
  explicit WalletPanelUI(content::WebUI* web_ui);
  WalletPanelUI(const WalletPanelUI&) = delete;
  WalletPanelUI& operator=(const WalletPanelUI&) = delete;
  ~WalletPanelUI() override;

  // Instantiates the implementor of the mojom::PanelHandlerFactory mojo
  // interface passing the pending receiver that will be internally bound.
  void BindInterface(
      mojo::PendingReceiver<brave_wallet::mojom::PanelHandlerFactory> receiver);

  // Binds the `LedgerBridgeService` requested by the trusted renderer.
  void BindInterface(
      mojo::PendingReceiver<brave_wallet::mojom::LedgerBridgeService> receiver);

  // Called with `LedgerBridge` coming from untrusted subframe.
  void BindLedgerBridge(
      mojo::PendingRemote<brave_wallet::mojom::LedgerBridge> bridge);

  // Called with `PolkadotBridge` coming from the untrusted subframe.
  void BindPolkadotBridge(
      mojo::PendingRemote<brave_wallet::mojom::PolkadotBridge> bridge);

  // Null until the bridge frame binds, and again once it goes away.
  brave_wallet::mojom::PolkadotBridge* GetPolkadotBridge();

  // How long `WaitForPolkadotBridge()` gives the bridge frame to bind.
  static constexpr base::TimeDelta kPolkadotBridgeBindTimeout =
      base::Seconds(15);

  // Runs `callback` with true once the bridge frame has bound. Runs with false
  // if the frame has not bound within `kPolkadotBridgeBindTimeout`.
  void WaitForPolkadotBridge(base::OnceCallback<void(bool)> callback);

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  void BindInterface(
      mojo::PendingReceiver<brave_rewards::mojom::RewardsPageHandler> receiver);
#endif

  // The bubble disappears by default when Trezor opens a popup window
  // from the wallet panel bubble. In order to prevent it we set a callback
  // to modify panel deactivation flag when necessary.
  void SetDeactivationCallback(
      base::RepeatingCallback<void(bool)> deactivation_callback);

  void SetTabWebContents(content::WebContents* tab_web_contents);

  // Called by the bubble hosting the panel when another window starts or stops
  // covering it. The WebUI decides what to do about it.
  void SetOccluded(bool occluded);

  bool is_occluded() const { return occluded_; }

  static constexpr std::string_view GetWebUIName() { return "WalletPanel"; }

 private:
  friend class brave_wallet::PolkadotWalletPanelUIBrowserTest;

  // brave_wallet::mojom::PanelHandlerFactory:
  void CreatePanelHandler(
      mojo::PendingReceiver<brave_wallet::mojom::PanelHandler> panel_receiver,
      mojo::PendingReceiver<brave_wallet::mojom::WalletHandler> wallet_receiver,
      mojo::PendingReceiver<brave_wallet::mojom::JsonRpcService>
          json_rpc_service,
      mojo::PendingReceiver<brave_wallet::mojom::BitcoinWalletService>
          bitcoin_rpc_service,
      mojo::PendingReceiver<brave_wallet::mojom::PolkadotWalletService>
          polkadot_wallet_service,
      mojo::PendingReceiver<brave_wallet::mojom::ZCashWalletService>
          zcash_service,
      mojo::PendingReceiver<brave_wallet::mojom::CardanoWalletService>
          cardano_wallet_service_receiver,
      mojo::PendingReceiver<brave_wallet::mojom::SwapService> swap_service,
      mojo::PendingReceiver<brave_wallet::mojom::SimulationService>
          simulation_service,
      mojo::PendingReceiver<brave_wallet::mojom::AssetRatioService>
          asset_ratio_service,
      mojo::PendingReceiver<brave_wallet::mojom::KeyringService>
          keyring_service,
      mojo::PendingReceiver<brave_wallet::mojom::BlockchainRegistry>
          blockchain_registry,
      mojo::PendingReceiver<brave_wallet::mojom::TxService> tx_service,
      mojo::PendingReceiver<brave_wallet::mojom::EthTxManagerProxy>
          eth_tx_manager_proxy,
      mojo::PendingReceiver<brave_wallet::mojom::SolanaTxManagerProxy>
          solana_tx_manager_proxy,
      mojo::PendingReceiver<brave_wallet::mojom::FilTxManagerProxy>
          fil_tx_manager_proxy,
      mojo::PendingReceiver<brave_wallet::mojom::BtcTxManagerProxy>
          bitcoin_tx_manager_proxy_receiver,
      mojo::PendingReceiver<brave_wallet::mojom::BraveWalletService>
          brave_wallet_service,
      mojo::PendingReceiver<brave_wallet::mojom::IpfsService>
          brave_wallet_ipfs_service_receiver,
      mojo::PendingReceiver<brave_wallet::mojom::MeldIntegrationService>
          meld_integration_service) override;

  // mojom::LedgerBridgeService:
  void BindLedgerBridge(mojo::PendingReceiver<brave_wallet::mojom::LedgerBridge>
                            receiver) override;

  void MaybeFuseLedgerBridge();

  void BindPanelHandler(
      mojo::PendingReceiver<brave_wallet::mojom::PanelHandler> panel_receiver);
  void FlushPolkadotBridgeWaiters(bool ready);

  std::unique_ptr<WalletPanelHandler> panel_handler_;
  bool occluded_ = false;
  std::unique_ptr<brave_wallet::WalletHandler> wallet_handler_;
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  std::unique_ptr<brave_rewards::mojom::RewardsPageHandler> rewards_handler_;
#endif
  base::WeakPtr<content::WebContents> tab_web_contents_;
  // Held until `tab_web_contents_` is set.
  mojo::PendingReceiver<brave_wallet::mojom::PanelHandler>
      pending_panel_receiver_;

  mojo::PendingRemote<brave_wallet::mojom::LedgerBridge> ledger_bridge_remote_;
  mojo::PendingReceiver<brave_wallet::mojom::LedgerBridge>
      ledger_bridge_receiver_;

  mojo::Remote<brave_wallet::mojom::PolkadotBridge> polkadot_bridge_remote_;
  std::vector<base::OnceCallback<void(bool)>> polkadot_bridge_waiters_;
  base::OneShotTimer polkadot_bridge_bind_timer_;

  mojo::Receiver<brave_wallet::mojom::LedgerBridgeService> service_receiver_{
      this};

  mojo::Receiver<brave_wallet::mojom::PanelHandlerFactory>
      panel_factory_receiver_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class WalletPanelUIConfig : public DefaultTopChromeWebUIConfig<WalletPanelUI> {
 public:
  WalletPanelUIConfig();

  // WebUIConfig::
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;

  // TopChromeWebUIConfig::
  bool ShouldAutoResizeHost() override;
};

#endif  // BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_PANEL_WALLET_PANEL_UI_H_
