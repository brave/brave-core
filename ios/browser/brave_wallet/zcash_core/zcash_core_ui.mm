// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_ui.h"

#include <utility>

#include "base/functional/bind.h"
#include "brave/components/zcash_core/resources/grit/zcash_core_generated_map.h"
#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_page_binding_ios.h"
#include "brave/ios/web/webui/brave_web_ui_ios_data_source.h"
#include "components/grit/brave_components_resources.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/webui/web_ui_ios.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"

namespace brave_wallet {

UntrustedZCashCoreUI::UntrustedZCashCoreUI(web::WebUIIOS* web_ui,
                                           const GURL& url)
    : web::WebUIIOSController(web_ui, url.GetHost()), url_(url) {
  // No strings, and JS (the wasm-bindgen glue) without i18n replacement.
  web::WebState* web_state = web_ui->GetWebState();
  BraveWebUIIOSDataSource* source = BraveWebUIIOSDataSource::CreateAndAdd(
      web_state->GetBrowserState(), url.host());
  source->AddResourcePaths(kZcashCoreGenerated);
  source->SetDefaultResource(IDR_BRAVE_WALLET_ZCASH_CORE_HTML);
  // As zcash_core_ui.cc on desktop, minus COOP/COEP, which WKWebView ignores
  // for this scheme. Every directive is set: the untrusted defaults don't
  // apply on iOS (see EnableContentSecurityPolicyHeader).
  source->EnableContentSecurityPolicyHeader();
  using Directive = network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(Directive::DefaultSrc,
                                        "default-src 'none';");
  source->OverrideContentSecurityPolicy(
      Directive::ScriptSrc,
      "script-src chrome-untrusted://resources 'self' 'wasm-unsafe-eval';");
  source->OverrideContentSecurityPolicy(Directive::WorkerSrc,
                                        "worker-src 'self';");
  source->OverrideContentSecurityPolicy(Directive::ConnectSrc,
                                        "connect-src 'self';");
  source->OverrideContentSecurityPolicy(Directive::BaseURI, "base-uri 'none';");
  source->OverrideContentSecurityPolicy(Directive::FormAction,
                                        "form-action 'none';");
  source->OverrideContentSecurityPolicy(Directive::FrameAncestors,
                                        "frame-ancestors 'none';");
  source->OverrideContentSecurityPolicy(Directive::TrustedTypes,
                                        "trusted-types zcash-core-worker;");

  // Not the launcher's hidden WebState: the page gets nothing to bind.
  if (!ZCashCorePageBindingIOS::FromWebState(web_state)) {
    return;
  }
  web_state->GetInterfaceBinderForMainFrame()->AddUntrustedInterface(
      url_, base::BindRepeating(&UntrustedZCashCoreUI::BindInterface,
                                base::Unretained(this)));
  bound_interface_ = true;
}

UntrustedZCashCoreUI::~UntrustedZCashCoreUI() {
  if (bound_interface_) {
    web_ui()
        ->GetWebState()
        ->GetInterfaceBinderForMainFrame()
        ->RemoveUntrustedInterface(url_, mojom::ZCashCoreHost::Name_);
  }
}

void UntrustedZCashCoreUI::BindInterface(
    mojo::PendingReceiver<mojom::ZCashCoreHost> receiver) {
  if (auto* binding =
          ZCashCorePageBindingIOS::FromWebState(web_ui()->GetWebState())) {
    binding->BindHost(std::move(receiver));
  }
}

}  // namespace brave_wallet
