/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/webui/chrome_untrusted_web_ui_configs.h"

#include "base/feature_list.h"
#include "brave/browser/ui/webui/cosmetic_filters/element_picker_ui.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "content/public/browser/webui_config_map.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/browser/ui/webui/brave_wallet/ledger/ledger_ui.h"
#include "brave/browser/ui/webui/brave_wallet/line_chart/line_chart_ui.h"
#include "brave/browser/ui/webui/brave_wallet/market/market_ui.h"
#include "brave/browser/ui/webui/brave_wallet/nft/nft_ui.h"
#include "brave/browser/ui/webui/brave_wallet/polkadot/polkadot_ui.h"
#include "brave/browser/ui/webui/brave_wallet/trezor/trezor_ui.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#if BUILDFLAG(ENABLE_SNAP)
#include "brave/browser/ui/webui/brave_wallet/snap_host/snap_host_ui.h"
#endif  // BUILDFLAG(ENABLE_SNAP)
#if BUILDFLAG(ENABLE_ZCASH_WASM_CORE)
#include "brave/browser/ui/webui/brave_wallet/zcash_core/zcash_core_ui.h"
#endif  // BUILDFLAG(ENABLE_ZCASH_WASM_CORE)
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ui/webui/ai_chat/ai_chat_untrusted_conversation_ui.h"
#include "brave/browser/ui/webui/ai_chat/chart_display_ui.h"
#include "brave/browser/ui/webui/ai_chat/code_sandbox_ui.h"
#include "brave/browser/ui/webui/ai_chat/leo_workspace_ui.h"
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS) && !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/brave_news/brave_news_ui.h"
#include "brave/components/brave_news/common/features.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS) && !BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/brave_vpn/vpn_panel_ui.h"
#endif  // !BUILDFLAG(IS_ANDROID)
#include "brave/components/brave_vpn/common/brave_vpn_utils.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)

#if BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
#include "brave/browser/ui/webui/playlist_ui.h"
#include "brave/components/playlist/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/browser/ui/webui/local_ai/on_device_speech_recognition_worker_ui.h"
#include "brave/components/local_ai/core/features.h"
#endif

namespace {

// Called at the end of RegisterChromeUntrustedWebUIConfigs() via the rewrite/
// plaster.
void RegisterBraveUntrustedWebUIConfigs() {
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<cosmetic_filters::UntrustedElementPickerUIConfig>());
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<market::UntrustedMarketUIConfig>());
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<nft::UntrustedNftUIConfig>());
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<line_chart::UntrustedLineChartUIConfig>());
#if !BUILDFLAG(IS_ANDROID)
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<ledger::UntrustedLedgerUIConfig>());
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<trezor::UntrustedTrezorUIConfig>());
#if BUILDFLAG(ENABLE_SNAP)
  if (brave_wallet::IsSnapFeatureEnabled()) {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<snap_host::UntrustedSnapHostUIConfig>());
  }
#endif  // BUILDFLAG(ENABLE_SNAP)
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<polkadot::UntrustedPolkadotUIConfig>());
#endif  // !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_ZCASH_WASM_CORE)
  content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
      std::make_unique<brave_wallet::UntrustedZCashCoreUIConfig>());
#endif  // BUILDFLAG(ENABLE_ZCASH_WASM_CORE)
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
#if BUILDFLAG(ENABLE_LOCAL_AI)
  if (base::FeatureList::IsEnabled(local_ai::kBraveOnDeviceSpeechRecognition)) {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<
            local_ai::UntrustedOnDeviceSpeechRecognitionWorkerUIConfig>());
  }
#endif
#if !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  if (brave_vpn::IsBraveVPNFeatureEnabled()) {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<UntrustedVPNPanelUIConfig>());
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)
#if BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
  if (base::FeatureList::IsEnabled(playlist::features::kPlaylist)) {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<playlist::UntrustedPlaylistUIConfig>());
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<playlist::UntrustedPlaylistPlayerUIConfig>());
  }
#endif  // BUILDFLAG(ENABLE_PLAYLIST_WEBUI)
#endif  // !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_AI_CHAT)
  if (ai_chat::features::IsAIChatEnabled()) {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<AIChatUntrustedConversationUIConfig>());
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<ai_chat::ChartDisplayUIConfig>());
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<ai_chat::CodeSandboxUIConfig>());
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<ai_chat::LeoWorkspaceUIConfig>());
  }
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#if BUILDFLAG(ENABLE_BRAVE_NEWS) && !BUILDFLAG(IS_ANDROID)
  if (base::FeatureList::IsEnabled(brave_news::features::kBraveNewsSidebar)) {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<BraveNewsUIConfig>());
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS) && !BUILDFLAG(IS_ANDROID)
}

}  // namespace

#include <chrome/browser/ui/webui/chrome_untrusted_web_ui_configs.cc>
