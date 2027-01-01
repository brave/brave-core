// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/playlist/playlist_tab_helper.h"

#import <Foundation/Foundation.h>

#include "brave/ios/browser/playlist/playlist_tab_helper_bridge.h"
#include "ios/web/public/js_messaging/script_message_dict_value.h"

namespace playlist {

PlaylistTabHelper::PlaylistTabHelper(web::WebState* web_state) {}

PlaylistTabHelper::~PlaylistTabHelper() = default;

void PlaylistTabHelper::SetBridge(id<PlaylistTabHelperBridge> bridge) {
  bridge_ = bridge;
}

void PlaylistTabHelper::OnMediaDetected(
    const web::ScriptMessageDictValue& item) {
  if (!bridge_) {
    return;
  }

  // The bridge consumes the item as an NSDictionary so it can be decoded into a
  // `PlaylistInfo` on the Swift side.
  [bridge_ onMediaDetected:const_cast<NSDictionary*>(item.data())];
}

}  // namespace playlist
