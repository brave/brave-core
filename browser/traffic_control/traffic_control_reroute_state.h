// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_TRAFFIC_CONTROL_TRAFFIC_CONTROL_REROUTE_STATE_H_
#define BRAVE_BROWSER_TRAFFIC_CONTROL_TRAFFIC_CONTROL_REROUTE_STATE_H_

#include <cstddef>

#include "base/time/time.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

namespace traffic_control {

// Tracks consecutive Traffic Control reroutes across tabs so redirect loops
// (e.g. a.com -> b.com -> a.com -> b.com across containers) are bounded and
// stopped.
class TrafficControlRerouteState
    : public content::WebContentsObserver,
      public content::WebContentsUserData<TrafficControlRerouteState> {
 public:
  // Maximum number of consecutive Traffic Control reroutes allowed in a single
  // chain before the next reroute is cancelled as a redirect loop.
  static constexpr size_t kMaxRerouteCount = 4;

  // Chains idle for longer than this duration are treated as finished.
  static constexpr base::TimeDelta kRerouteChainTimeout = base::Seconds(30);

  ~TrafficControlRerouteState() override;

  TrafficControlRerouteState(const TrafficControlRerouteState&) = delete;
  TrafficControlRerouteState& operator=(const TrafficControlRerouteState&) =
      delete;

  // Records that |web_contents| was opened by Traffic Control as hop
  // |reroute_count| of a reroute chain.
  static void RecordReroute(content::WebContents* web_contents,
                            size_t reroute_count);

  // Returns the active reroute count for |handle| on |web_contents|, or 0 if
  // this navigation starts a fresh chain (e.g. omnibox navigation, user click
  // after commit, or expired chain).
  static size_t GetActiveRerouteCount(content::WebContents* web_contents,
                                      content::NavigationHandle& handle);

  // content::WebContentsObserver:
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;

 private:
  friend class content::WebContentsUserData<TrafficControlRerouteState>;

  explicit TrafficControlRerouteState(content::WebContents* web_contents);

  size_t reroute_count_ = 0;
  base::TimeTicks last_reroute_time_;
  bool has_committed_page_ = false;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace traffic_control

#endif  // BRAVE_BROWSER_TRAFFIC_CONTROL_TRAFFIC_CONTROL_REROUTE_STATE_H_
