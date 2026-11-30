// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_SAVED_TAB_GROUPS_BRAVE_TAB_GROUP_SYNC_TAB_HELPER_H_
#define BRAVE_IOS_BROWSER_SAVED_TAB_GROUPS_BRAVE_TAB_GROUP_SYNC_TAB_HELPER_H_

#import <Foundation/Foundation.h>
#include <stdint.h>

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "components/saved_tab_groups/public/types.h"
#include "ios/web/public/web_state_observer.h"
#include "ios/web/public/web_state_user_data.h"

// Reports a committed navigation for a tab that belongs to a saved group.
class BraveTabGroupSyncTabHelper
    : public web::WebStateObserver,
      public web::WebStateUserData<BraveTabGroupSyncTabHelper> {
 public:
  ~BraveTabGroupSyncTabHelper() override;

  BraveTabGroupSyncTabHelper(const BraveTabGroupSyncTabHelper&) = delete;
  BraveTabGroupSyncTabHelper& operator=(const BraveTabGroupSyncTabHelper&) =
      delete;

  void SetTabGroup(NSUUID* group_id, int32_t sync_tab_id);

 private:
  friend class web::WebStateUserData<BraveTabGroupSyncTabHelper>;

  explicit BraveTabGroupSyncTabHelper(web::WebState* web_state);

  void DidFinishNavigation(web::WebState* web_state,
                           web::NavigationContext* navigation_context) override;
  void WebStateDestroyed(web::WebState* web_state) override;

  raw_ptr<web::WebState> web_state_;
  std::optional<tab_groups::LocalTabGroupID> group_id_;
  int32_t sync_tab_id_ = 0;
  base::ScopedObservation<web::WebState, web::WebStateObserver> observation_;
};

#endif  // BRAVE_IOS_BROWSER_SAVED_TAB_GROUPS_BRAVE_TAB_GROUP_SYNC_TAB_HELPER_H_
