// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_UI_H_
#define BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_UI_H_

#include <memory>

#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "ui/webui/untrusted_web_ui_controller.h"

namespace brave_wallet {

// chrome-untrusted://zcash-core/: hidden page hosting the Zcash wallet core
// wasm (see components/brave_wallet_ui/zcash_core/). Cross-origin isolated
// so the core's Worker can block on SharedArrayBuffer; no network access.
class UntrustedZCashCoreUI : public ui::UntrustedWebUIController,
                             public ui::EnableMojoWebUI {
 public:
  explicit UntrustedZCashCoreUI(content::WebUI* web_ui);
  UntrustedZCashCoreUI(const UntrustedZCashCoreUI&) = delete;
  UntrustedZCashCoreUI& operator=(const UntrustedZCashCoreUI&) = delete;
  ~UntrustedZCashCoreUI() override;

  void BindInterface(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);

 private:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class UntrustedZCashCoreUIConfig : public content::WebUIConfig {
 public:
  UntrustedZCashCoreUIConfig();
  ~UntrustedZCashCoreUIConfig() override = default;

  std::unique_ptr<content::WebUIController> CreateWebUIController(
      content::WebUI* web_ui,
      const GURL& url) override;
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_UI_H_
