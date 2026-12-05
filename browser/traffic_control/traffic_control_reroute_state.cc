// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/traffic_control/traffic_control_reroute_state.h"

#include "brave/browser/traffic_control/traffic_control_tab_utils.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"

namespace traffic_control {

TrafficControlRerouteState::TrafficControlRerouteState(
    content::WebContents* web_contents)
    : content::WebContentsObserver(web_contents),
      content::WebContentsUserData<TrafficControlRerouteState>(*web_contents) {}

TrafficControlRerouteState::~TrafficControlRerouteState() = default;

// static
void TrafficControlRerouteState::RecordReroute(
    content::WebContents* web_contents,
    size_t reroute_count) {
  if (!web_contents) {
    return;
  }
  CreateForWebContents(web_contents);
  auto* state = FromWebContents(web_contents);
  state->reroute_count_ = reroute_count;
  state->last_reroute_time_ = base::TimeTicks::Now();
  state->has_committed_page_ = false;
}

// static
size_t TrafficControlRerouteState::GetActiveRerouteCount(
    content::WebContents* web_contents,
    content::NavigationHandle& handle) {
  if (!web_contents) {
    return 0;
  }
  auto* state = FromWebContents(web_contents);
  if (!state || state->reroute_count_ == 0) {
    return 0;
  }
  if (!handle.WasServerRedirect() &&
      IsOmniboxNavigation(handle.GetPageTransition())) {
    return 0;
  }
  if (state->has_committed_page_ && handle.HasUserGesture() &&
      !handle.WasServerRedirect()) {
    return 0;
  }
  if (base::TimeTicks::Now() - state->last_reroute_time_ >
      kRerouteChainTimeout) {
    return 0;
  }
  return state->reroute_count_;
}

void TrafficControlRerouteState::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInPrimaryMainFrame() ||
      !navigation_handle->HasCommitted() ||
      navigation_handle->IsSameDocument() || navigation_handle->IsErrorPage()) {
    return;
  }

  if (!has_committed_page_) {
    has_committed_page_ = true;
    return;
  }

  if (navigation_handle->HasUserGesture() ||
      IsOmniboxNavigation(navigation_handle->GetPageTransition())) {
    reroute_count_ = 0;
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(TrafficControlRerouteState);

}  // namespace traffic_control
