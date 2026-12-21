/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "build/build_config.h"
#include "content/browser/renderer_host/frame_tree.h"
#include "content/browser/renderer_host/frame_tree_node.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_ANDROID)
#include "content/browser/renderer_host/navigator.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#endif

namespace {

GURL GetTopDocumentGURL(content::FrameTreeNode* frame_tree_node) {
  GURL gurl;
#if BUILDFLAG(IS_ANDROID)
  // On Android, a base URL can be set for the frame. If this the case, it is
  // the URL to use for cookies.
  content::NavigationEntry* last_committed_entry =
      frame_tree_node->navigator().controller().GetLastCommittedEntry();
  if (last_committed_entry)
    gurl = last_committed_entry->GetBaseURLForDataURL();
#endif
  if (gurl.is_empty())
    gurl = frame_tree_node->frame_tree().root()->current_url();
  return gurl;
}

}  // namespace

#include <content/browser/renderer_host/navigation_request.cc>

namespace content {

bool NavigationHandle::HasBypassRedirectChecksForNextRedirect(
    FrameTreeNodeId frame_tree_node_id,
    int64_t navigation_id,
    const GURL& from_url,
    const GURL& target_url) {
  FrameTreeNode* frame_tree_node =
      FrameTreeNode::GloballyFindByID(frame_tree_node_id);
  if (!frame_tree_node) {
    return false;
  }
  NavigationRequest* request = frame_tree_node->navigation_request();
  if (!request || request->GetNavigationId() != navigation_id) {
    return false;
  }

  return request->HasBypassRedirectChecksForNextRedirect(from_url, target_url);
}

bool NavigationRequest::HasBypassRedirectChecksForNextRedirect(
    const GURL& from_url,
    const GURL& target_url) {
  // Only peek: the authorization is consumed by NavigationURLLoaderImpl once
  // the redirect reaches it, so put it back whatever the outcome.
  const std::optional<BypassRedirectChecksAuthorization> authorization =
      bypass_redirect_checks_authorization_;
  const bool bypass =
      ConsumeBypassRedirectChecksForNextRedirect(from_url, target_url);
  bypass_redirect_checks_authorization_ = authorization;
  return bypass;
}

bool NavigationHandle::BrowsingInstanceSwappedForPageTransition() const {
  return false;
}

bool NavigationRequest::BrowsingInstanceSwappedForPageTransition() const {
  return browsing_context_group_swap_.swapped_for_page_transition();
}

}  // namespace content
