/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "content/browser/renderer_host/frame_tree_node.h"

#include <content/browser/renderer_host/navigation_request.cc>

namespace content {

bool NavigationHandle::HasBypassRedirectChecksForNextRedirect(
    FrameTreeNodeId frame_tree_node_id,
    int64_t navigation_id) {
  FrameTreeNode* frame_tree_node =
      FrameTreeNode::GloballyFindByID(frame_tree_node_id);
  if (!frame_tree_node) {
    return false;
  }
  NavigationRequest* request = frame_tree_node->navigation_request();
  if (!request || request->GetNavigationId() != navigation_id) {
    return false;
  }

  // Only peek: the flag is consumed by NavigationURLLoaderImpl once the
  // redirect reaches it, so put it back.
  const bool bypass = request->ConsumeBypassRedirectChecksForNextRedirect();
  request->SetBypassRedirectChecksForNextRedirect(bypass);
  return bypass;
}

bool NavigationHandle::BrowsingInstanceSwappedForPageTransition() const {
  return false;
}

bool NavigationRequest::BrowsingInstanceSwappedForPageTransition() const {
  return browsing_context_group_swap_.swapped_for_page_transition();
}

}  // namespace content
