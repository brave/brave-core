// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/cosmetic_filters/element_picker_ui.h"

#include <string>
#include <utility>

#include "base/feature_list.h"
#include "brave/browser/cosmetic_filters/cosmetic_filters_tab_helper.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/cosmetic_filters/resources/grit/cosmetic_filters_generated.h"
#include "components/grit/brave_components_resources.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/base/webui/resource_path.h"
#include "ui/webui/webui_util.h"

namespace cosmetic_filters {

namespace {

// Only the card itself, not the rest of the cosmetic filters resources: the
// page side of the picker is injected into the page, never served from here.
constexpr webui::ResourcePath kResources[] = {
    {"element_picker_card.bundle.js",
     IDR_COSMETIC_FILTERS_ELEMENT_PICKER_CARD_BUNDLE_JS},
};

}  // namespace

UntrustedElementPickerUI::UntrustedElementPickerUI(content::WebUI* web_ui)
    : ui::UntrustedWebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kElementPickerURL);

  webui::SetupWebUIDataSource(source, kResources,
                              IDR_COSMETIC_FILTERS_ELEMENT_PICKER_HTML);

  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::DefaultSrc, "default-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc, "script-src 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FontSrc,
      "font-src chrome-untrusted://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ImgSrc, "img-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc, "frame-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ObjectSrc, "object-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FormAction, "form-action 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::BaseURI, "base-uri 'none';");

  // The card builds its shadow DOM from markup bundled with it, see
  // `element_picker_card.ts`.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::TrustedTypes,
      "trusted-types element-picker-card;");

  // The card is framed by whichever page the user launched the picker on, so
  // any http(s) ancestor has to be allowed. This is not an opening for sites
  // to frame the card themselves: content/ only lets the browser process
  // navigate a web page's subframe to `chrome-untrusted://`.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameAncestors,
      "frame-ancestors http: https:;");
  source->DisableDenyXFrameOptions();
}

UntrustedElementPickerUI::~UntrustedElementPickerUI() = default;

void UntrustedElementPickerUI::BindInterface(
    mojo::PendingReceiver<mojom::ElementPickerCardHandler> receiver) {
  CosmeticFiltersTabHelper::BindElementPickerCardHandler(
      web_ui()->GetRenderFrameHost(), std::move(receiver));
}

WEB_UI_CONTROLLER_TYPE_IMPL(UntrustedElementPickerUI)

UntrustedElementPickerUIConfig::UntrustedElementPickerUIConfig()
    : WebUIConfig(content::kChromeUIUntrustedScheme, kElementPickerHost) {}

UntrustedElementPickerUIConfig::~UntrustedElementPickerUIConfig() = default;

bool UntrustedElementPickerUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  return base::FeatureList::IsEnabled(
      brave_shields::features::kBraveShieldsElementPicker);
}

std::unique_ptr<content::WebUIController>
UntrustedElementPickerUIConfig::CreateWebUIController(content::WebUI* web_ui,
                                                      const GURL& url) {
  return std::make_unique<UntrustedElementPickerUI>(web_ui);
}

}  // namespace cosmetic_filters
