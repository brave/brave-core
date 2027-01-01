// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_UI_IOS_H_
#define BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_UI_IOS_H_

#include "brave/components/brave_recap/common/brave_recap.mojom.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

class GURL;

namespace web {
class WebUIIOS;
}  // namespace web

// brave://recap: a shareable summary of the profile's lifetime Shields stats.
class BraveRecapUIIOS : public web::WebUIIOSController,
                        public brave_recap::mojom::RecapUIHandler {
 public:
  BraveRecapUIIOS(web::WebUIIOS* web_ui, const GURL& url);
  ~BraveRecapUIIOS() override;

  BraveRecapUIIOS(const BraveRecapUIIOS&) = delete;
  BraveRecapUIIOS& operator=(const BraveRecapUIIOS&) = delete;

  // brave_recap::mojom::RecapUIHandler:
  void OpenTab(const GURL& url) override;

 private:
  void BindInterface(
      mojo::PendingReceiver<brave_recap::mojom::RecapUIHandler> receiver);

  mojo::Receiver<brave_recap::mojom::RecapUIHandler> receiver_{this};
};

#endif  // BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_UI_IOS_H_
