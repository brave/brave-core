// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_CONTROLLER_CLIENT_H_
#define BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_CONTROLLER_CLIENT_H_

#include <string>

#include "ios/components/security_interstitials/ios_blocking_page_controller_client.h"
#include "url/gurl.h"

namespace brave_shields {

class DomainBlockControllerClient
    : public security_interstitials::IOSBlockingPageControllerClient {
 public:
  DomainBlockControllerClient(web::WebState* web_state,
                              const GURL& request_url,
                              const std::string& app_locale);
  DomainBlockControllerClient(const DomainBlockControllerClient&) = delete;
  DomainBlockControllerClient& operator=(const DomainBlockControllerClient&) =
      delete;
  ~DomainBlockControllerClient() override;

  // security_interstitials::IOSBlockingPageControllerClient:
  void GoBack() override;
  void Proceed() override;

 private:
  const GURL request_url_;
};

}  // namespace brave_shields

#endif  // BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_CONTROLLER_CLIENT_H_
