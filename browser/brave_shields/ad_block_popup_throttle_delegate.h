// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_POPUP_THROTTLE_DELEGATE_H_
#define BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_POPUP_THROTTLE_DELEGATE_H_

#include <memory>

#include "brave/components/brave_shields/content/browser/ad_block_popup_navigation_throttle.h"
#include "content/public/browser/weak_document_ptr.h"
#include "url/origin.h"

namespace brave_shields {

// Reports blocked popup origins and offers eligible requests for recovery.
class AdBlockPopupThrottleDelegate
    : public AdBlockPopupNavigationThrottle::Delegate {
 public:
  AdBlockPopupThrottleDelegate();
  AdBlockPopupThrottleDelegate(const AdBlockPopupThrottleDelegate&) = delete;
  AdBlockPopupThrottleDelegate& operator=(const AdBlockPopupThrottleDelegate&) =
      delete;
  ~AdBlockPopupThrottleDelegate() override;

  // AdBlockPopupNavigationThrottle::Delegate:
  void PrepareRetry(const AdBlockPopupOpener& opener,
                    content::NavigationHandle& handle) override;
  void OnPopupBlocked(content::WeakDocumentPtr opener,
                      const url::Origin& blocked_origin) override;

 private:
  struct Retry;
  std::unique_ptr<Retry> retry_;
};

}  // namespace brave_shields

#endif  // BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_POPUP_THROTTLE_DELEGATE_H_
