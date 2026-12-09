/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/agent/agent_setting.h"

#include <initializer_list>

#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

TEST(AgentSettingTest, StartsDisabled) {
  AgentSetting setting;
  EXPECT_FALSE(setting.enabled());
}

TEST(AgentSettingTest, ReportedChangeNotifications) {
  AgentSetting setting;

  // Initial report of a default doesn't notify.
  EXPECT_FALSE(setting.OnReported(false));
  EXPECT_FALSE(setting.enabled());

  // Reported change notifications are observed.
  EXPECT_TRUE(setting.OnReported(true));
  EXPECT_TRUE(setting.enabled());

  // Subsequent report of a default after a change notifies.
  EXPECT_TRUE(setting.OnReported(false));
  EXPECT_FALSE(setting.enabled());
}

// A same-value report with no request from this browser behind it, e.g. the
// outcome of another browser's request, is dropped.
TEST(AgentSettingTest, RepeatedReportWithoutRequestDoesNotNotify) {
  AgentSetting setting;
  EXPECT_TRUE(setting.OnReported(true));
  EXPECT_FALSE(setting.OnReported(true));
  EXPECT_TRUE(setting.enabled());
}

// Only the agent's report changes the value.
TEST(AgentSettingTest, RequestDoesNotChangeValue) {
  AgentSetting setting;
  setting.Request(true);
  EXPECT_FALSE(setting.enabled());
}

TEST(AgentSettingTest, ResponseNotifiesOnce) {
  AgentSetting setting;
  for (auto response : {true, false}) {
    SCOPED_TRACE(response);
    setting.Request(true);
    EXPECT_TRUE(setting.OnReported(response));
    EXPECT_EQ(setting.enabled(), response);
    EXPECT_FALSE(setting.OnReported(response));
  }
}

// The agent declines by reporting the unchanged value. Observers must hear
// about it so an optimistic UI update can be undone.
TEST(AgentSettingTest, DeclinedRequestNotifies) {
  AgentSetting setting;
  setting.Request(true);
  EXPECT_TRUE(setting.OnReported(false));
  EXPECT_FALSE(setting.enabled());
  EXPECT_FALSE(setting.OnReported(false));
}

// Asking for the value that's already set leaves nothing for the UI to undo.
TEST(AgentSettingTest, RequestForCurrentValueDoesNotNotify) {
  AgentSetting setting;
  EXPECT_TRUE(setting.OnReported(true));
  setting.Request(true);
  EXPECT_FALSE(setting.OnReported(true));
}

// Only the latest request matters: the UI shows the last value asked for.
TEST(AgentSettingTest, LatestRequestWins) {
  AgentSetting setting;
  setting.Request(true);
  setting.Request(false);
  EXPECT_FALSE(setting.OnReported(false));
  EXPECT_FALSE(setting.enabled());
}

// Another browser's same-value report can arrive before the answer to this
// browser's request. It is forwarded, which briefly undoes the optimistic UI,
// and the answer that follows still gets through if it is a change. If this
// browser's request is declined, then the decline is dropped, and the UI
// already shows the value it carries.
TEST(AgentSettingTest, OtherReportBeforeAnswer) {
  for (bool response : {true, false}) {
    SCOPED_TRACE(response);
    AgentSetting setting;
    setting.Request(true);
    // Another browser's same-value report arrives first and is forwarded.
    EXPECT_TRUE(setting.OnReported(false));
    // This browser's answer gets through only if it is a change.
    EXPECT_EQ(setting.OnReported(response), response);
    EXPECT_EQ(setting.enabled(), response);
  }
}

}  // namespace brave_vpn::v2
