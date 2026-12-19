// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_PAGE_H_
#define BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_PAGE_H_

#include <memory>
#include <string>

#include "ios/components/security_interstitials/ios_security_interstitial_page.h"

namespace brave_shields {

class DomainBlockControllerClient;

class DomainBlockPage
    : public security_interstitials::IOSSecurityInterstitialPage {
 public:
  DomainBlockPage(web::WebState* web_state,
                  const GURL& request_url,
                  std::unique_ptr<DomainBlockControllerClient> client);
  DomainBlockPage(const DomainBlockPage&) = delete;
  DomainBlockPage& operator=(const DomainBlockPage&) = delete;
  ~DomainBlockPage() override;

  // security_interstitials::IOSSecurityInterstitialPage:
  std::string GetHtmlContents() const override;
  void HandleCommand(
      security_interstitials::SecurityInterstitialCommand command) override;

 protected:
  // security_interstitials::IOSSecurityInterstitialPage:
  bool ShouldCreateNewNavigation() const override;
  void PopulateInterstitialStrings(
      base::DictValue& load_time_data) const override;

 private:
  std::unique_ptr<DomainBlockControllerClient> controller_;
};

}  // namespace brave_shields

#endif  // BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_PAGE_H_
