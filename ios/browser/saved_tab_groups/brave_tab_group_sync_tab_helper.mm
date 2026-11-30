// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/saved_tab_groups/brave_tab_group_sync_tab_helper.h"

#include "base/containers/span.h"
#include "base/strings/sys_string_conversions.h"
#include "brave/ios/browser/saved_tab_groups/brave_tab_group_sync_bridge.h"
#include "brave/ios/browser/saved_tab_groups/brave_tab_group_sync_model.h"
#include "brave/ios/browser/saved_tab_groups/tab_group_id.h"
#include "ios/web/public/navigation/navigation_context.h"
#include "net/base/apple/url_conversions.h"

namespace tab_groups::utils {

bool IsSaveableNavigation(web::NavigationContext* navigation_context);
}  // namespace tab_groups::utils

BraveTabGroupSyncTabHelper::BraveTabGroupSyncTabHelper(web::WebState* web_state)
    : web_state_(web_state), observation_(this) {
  observation_.Observe(web_state);
}

BraveTabGroupSyncTabHelper::~BraveTabGroupSyncTabHelper() {
  observation_.Reset();
}

void BraveTabGroupSyncTabHelper::SetTabGroup(NSUUID* group_id,
                                             int32_t sync_tab_id) {
  if (!group_id || sync_tab_id <= 0) {
    group_id_.reset();
    sync_tab_id_ = 0;
    return;
  }
  uint8_t bytes[16];
  [group_id getUUIDBytes:bytes];
  group_id_ =
      brave::TabGroupIdFromUuidBytes(base::span<const uint8_t, 16>(bytes));
  sync_tab_id_ = sync_tab_id;
}

void BraveTabGroupSyncTabHelper::DidFinishNavigation(
    web::WebState* web_state,
    web::NavigationContext* navigation_context) {
  if (!group_id_ || sync_tab_id_ <= 0) {
    return;
  }
  id<BraveTabGroupSyncLocalModel> model =
      [BraveTabGroupSyncLocalModels sharedModel];
  if (model && [model isLocalObservationPaused]) {
    return;
  }
  if (!tab_groups::utils::IsSaveableNavigation(navigation_context)) {
    return;
  }

  uint8_t bytes[16];
  brave::UuidBytesFromTabGroupId(*group_id_, base::span<uint8_t, 16>(bytes));
  NSUUID* group_id = [[NSUUID alloc] initWithUUIDBytes:bytes];
  [BraveTabGroupSyncPush
      navigateTabWithSyncTabID:sync_tab_id_
                       groupID:group_id
                         title:base::SysUTF16ToNSString(web_state->GetTitle())
                           URL:net::NSURLWithGURL(
                                   navigation_context->GetUrl())];
}

void BraveTabGroupSyncTabHelper::WebStateDestroyed(web::WebState* web_state) {
  observation_.Reset();
  web_state_ = nullptr;
}
