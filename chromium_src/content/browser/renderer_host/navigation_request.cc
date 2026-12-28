/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <memory>

#include "base/supports_user_data.h"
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

namespace {

// The redirect target for which SetBypassRedirectChecksForNextRedirectTo()
// authorized the next redirect to bypass redirect checks.
class BypassRedirectChecksTarget : public base::SupportsUserData::Data {
 public:
  explicit BypassRedirectChecksTarget(const GURL& url) : url_(url) {}

  const GURL& url() const { return url_; }

  static constexpr char kUserDataKey[] = "BypassRedirectChecksTarget";

 private:
  const GURL url_;
};

NavigationRequest* FindNavigationRequest(FrameTreeNodeId frame_tree_node_id,
                                         int64_t navigation_id) {
  FrameTreeNode* frame_tree_node =
      FrameTreeNode::GloballyFindByID(frame_tree_node_id);
  if (!frame_tree_node) {
    return nullptr;
  }
  NavigationRequest* request = frame_tree_node->navigation_request();
  if (!request || request->GetNavigationId() != navigation_id) {
    return nullptr;
  }
  return request;
}

// Whether a pending bypass, if any, applies to a redirect to `new_url`.
bool BypassAppliesTo(const NavigationHandle& handle, const GURL& new_url) {
  const auto* target = static_cast<const BypassRedirectChecksTarget*>(
      handle.GetUserData(BypassRedirectChecksTarget::kUserDataKey));
  // Without a target the bypass was set by upstream code, which binds it to
  // nothing. A target still binds a bypass that upstream code sets after it,
  // before the redirect it was set for arrives, so that case fails closed.
  return !target || target->url() == new_url;
}

}  // namespace

bool NavigationHandle::HasBypassRedirectChecksForNextRedirect(
    FrameTreeNodeId frame_tree_node_id,
    int64_t navigation_id,
    const GURL& new_url) {
  NavigationRequest* request =
      FindNavigationRequest(frame_tree_node_id, navigation_id);
  if (!request) {
    return false;
  }

  // Only peek: the flag is consumed by NavigationURLLoaderImpl once the
  // redirect reaches it, so put it back.
  const bool bypass = request->ConsumeBypassRedirectChecksForNextRedirect();
  request->SetBypassRedirectChecksForNextRedirect(bypass);
  return bypass && BypassAppliesTo(*request, new_url);
}

void NavigationHandle::SetBypassRedirectChecksForNextRedirectTo(
    FrameTreeNodeId frame_tree_node_id,
    int64_t navigation_id,
    const GURL& new_url) {
  NavigationRequest* request =
      FindNavigationRequest(frame_tree_node_id, navigation_id);
  if (!request) {
    return;
  }
  request->SetBypassRedirectChecksForNextRedirect(true);
  request->SetUserData(BypassRedirectChecksTarget::kUserDataKey,
                       std::make_unique<BypassRedirectChecksTarget>(new_url));
}

bool NavigationHandle::ConsumeBypassRedirectChecksForRedirectTo(
    const GURL& new_url) {
  const bool bypass = ConsumeBypassRedirectChecksForNextRedirect() &&
                      BypassAppliesTo(*this, new_url);
  // The target goes with the bypass it was set for, whichever redirect that
  // turns out to be.
  RemoveUserData(BypassRedirectChecksTarget::kUserDataKey);
  return bypass;
}

bool NavigationHandle::BrowsingInstanceSwappedForPageTransition() const {
  return false;
}

bool NavigationRequest::BrowsingInstanceSwappedForPageTransition() const {
  return browsing_context_group_swap_.swapped_for_page_transition();
}

}  // namespace content
