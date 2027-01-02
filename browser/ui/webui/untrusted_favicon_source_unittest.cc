// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/untrusted_favicon_source.h"

#include "chrome/test/base/testing_profile.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

class UntrustedFaviconSourceTest : public testing::Test {
 protected:
  content::BrowserTaskEnvironment task_environment_;
  TestingProfile profile_;
  UntrustedFaviconSource source_{&profile_};
};

TEST_F(UntrustedFaviconSourceTest, AllowsListedUntrustedOrigins) {
  constexpr char kOrigin[] = "chrome-untrusted://leo-ai-conversation-entries";
  EXPECT_EQ(source_.GetAccessControlAllowOriginForOrigin(kOrigin), kOrigin);
}

TEST_F(UntrustedFaviconSourceTest, DeniesOtherOrigins) {
  for (const char* origin : {
           "chrome-untrusted://news",
           "chrome://leo-ai",
           "https://example.com",
       }) {
    SCOPED_TRACE(origin);
    EXPECT_EQ(source_.GetAccessControlAllowOriginForOrigin(origin), "");
  }
}
