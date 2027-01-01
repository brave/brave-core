// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_COSMETIC_FILTERS_ELEMENT_PICKER_UI_H_
#define BRAVE_BROWSER_UI_WEBUI_COSMETIC_FILTERS_ELEMENT_PICKER_UI_H_

#include <memory>

#include "brave/components/cosmetic_filters/common/element_picker_card.mojom.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "ui/webui/untrusted_web_ui_controller.h"

namespace content {
class BrowserContext;
class WebUI;
}  // namespace content

namespace cosmetic_filters {

// Hosts the element picker card (`chrome-untrusted://element-picker`). The
// card is embedded as a subframe of the page the user is picking an element
// on, so that page script cannot read the card's DOM or observe its input
// events. Only the browser process ever navigates a frame here: renderer
// initiated navigations to `chrome-untrusted://` from web content stay blocked
// by content/ (see `RenderProcessHostImpl::FilterURL()`).
class UntrustedElementPickerUI : public ui::UntrustedWebUIController {
 public:
  explicit UntrustedElementPickerUI(content::WebUI* web_ui);
  UntrustedElementPickerUI(const UntrustedElementPickerUI&) = delete;
  UntrustedElementPickerUI& operator=(const UntrustedElementPickerUI&) = delete;
  ~UntrustedElementPickerUI() override;

  void BindInterface(
      mojo::PendingReceiver<mojom::ElementPickerCardHandler> receiver);

 private:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class UntrustedElementPickerUIConfig : public content::WebUIConfig {
 public:
  UntrustedElementPickerUIConfig();
  ~UntrustedElementPickerUIConfig() override;

  // content::WebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
  std::unique_ptr<content::WebUIController> CreateWebUIController(
      content::WebUI* web_ui,
      const GURL& url) override;
};

}  // namespace cosmetic_filters

#endif  // BRAVE_BROWSER_UI_WEBUI_COSMETIC_FILTERS_ELEMENT_PICKER_UI_H_
