/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/chrome_browser_main_win.h"

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "brave/components/constants/brave_switches.h"
#include "testing/gtest/include/gtest/gtest.h"

TEST(BraveChromeBrowserMainWinTest, FilterRendezvousCommandLineKeepsTor) {
  base::CommandLine input(base::FilePath(L"brave.exe"));
  input.AppendSwitch(switches::kTor);
  input.AppendArg("https://brave.com");

  const base::CommandLine filtered =
      ChromeBrowserMainPartsWin::FilterRendezvousCommandLine(input);

  EXPECT_TRUE(filtered.HasSwitch(switches::kTor));
  ASSERT_EQ(filtered.GetArgs().size(), 1u);
  EXPECT_EQ(filtered.GetArgs()[0], L"https://brave.com");
}
