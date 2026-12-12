// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_TAB_STORAGE_H_
#define BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_TAB_STORAGE_H_

#include <string>

#include "ios/web/public/web_state_user_data.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"

class GURL;

namespace brave_shields {

// Per-tab set of sites the user chose to proceed to from the domain block
// interstitial. Keyed by eTLD+1.
class DomainBlockTabStorage
    : public web::WebStateUserData<DomainBlockTabStorage> {
 public:
  DomainBlockTabStorage(const DomainBlockTabStorage&) = delete;
  DomainBlockTabStorage& operator=(const DomainBlockTabStorage&) = delete;
  ~DomainBlockTabStorage() override;

  static DomainBlockTabStorage* GetOrCreate(web::WebState* web_state);

  // Records that the user chose to proceed to url's site in this tab.
  // Matching is by eTLD+1 (private registries included), falling back to
  // the host for URLs with no registrable domain such as IPs or localhost.
  // The allowance is not persisted and ends with the WebState.
  void AllowDomain(const GURL& url);

  // If the given domain has previously been allowed by this tab storage.
  bool IsDomainAllowed(const GURL& url) const;

 private:
  explicit DomainBlockTabStorage(web::WebState* web_state);
  friend class web::WebStateUserData<DomainBlockTabStorage>;

  absl::flat_hash_set<std::string> allowed_domains_;
};

}  // namespace brave_shields

#endif  // BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_TAB_STORAGE_H_
