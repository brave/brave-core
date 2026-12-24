/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <ui/webui/webui_util_unittest.cc>

namespace webui {
namespace {

TEST_F(UiWebUIUtilTest, BraveRestrictsUntrustedScriptSrc) {
  EXPECT_CALL(delegate_, LoadDataResourceString(kTestHtmlResourceId))
      .WillOnce(testing::Return(std::string(kHtmlWithImportMap)));

  FakeWebUIDataSource source("chrome-untrusted://my-webui/");
  SetupWebUIDataSource(&source, {}, kTestHtmlResourceId);

  EXPECT_EQ("script-src chrome-untrusted://resources 'self';",
            source.GetContentSecurityPolicy(
                network::mojom::CSPDirectiveName::ScriptSrc));
}

}  // namespace
}  // namespace webui
