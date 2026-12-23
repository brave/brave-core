// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/brave_wallet/zcash_core/zcash_core_ui.h"

#include <utility>

#include "brave/browser/brave_wallet/zcash_core/zcash_core_page_binding.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/zcash_core/resources/grit/zcash_core_generated_map.h"
#include "components/grit/brave_components_resources.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/webui/webui_util.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

UntrustedZCashCoreUI::UntrustedZCashCoreUI(content::WebUI* web_ui)
    : ui::UntrustedWebUIController(web_ui),
      ui::EnableMojoWebUI(web_ui, false, false) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kUntrustedZCashCoreURL);
  webui::SetupWebUIDataSource(source, kZcashCoreGenerated,
                              IDR_BRAVE_WALLET_ZCASH_CORE_HTML);
  // Deny everything not granted explicitly.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::DefaultSrc, "default-src 'none';");
  // The page bundle.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc,
      "script-src chrome-untrusted://resources 'self';");
  // worker-src falls back to script-src once child-src is no longer 'none'.
  // Pin worker-src and frame-src so both stay closed.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc, "frame-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::WorkerSrc, "worker-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ConnectSrc, "connect-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::BaseURI, "base-uri 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FormAction, "form-action 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameAncestors,
      "frame-ancestors 'none';");
}

UntrustedZCashCoreUI::~UntrustedZCashCoreUI() = default;

void UntrustedZCashCoreUI::BindInterface(
    mojo::PendingReceiver<mojom::ZCashCoreHost> receiver) {
  auto* binding =
      ZCashCorePageBinding::FromWebContents(web_ui()->GetWebContents());
  if (!binding) {
    // Not the launcher's hidden WebContents.
    return;
  }
  binding->BindHost(std::move(receiver));
}

WEB_UI_CONTROLLER_TYPE_IMPL(UntrustedZCashCoreUI)

UntrustedZCashCoreUIConfig::UntrustedZCashCoreUIConfig()
    : content::WebUIConfig(content::kChromeUIUntrustedScheme,
                           kUntrustedZCashCoreHost) {}

std::unique_ptr<content::WebUIController>
UntrustedZCashCoreUIConfig::CreateWebUIController(content::WebUI* web_ui,
                                                  const GURL& url) {
  return std::make_unique<UntrustedZCashCoreUI>(web_ui);
}

}  // namespace brave_wallet
