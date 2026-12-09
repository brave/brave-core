/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/tor/test/tor_test_utils.h"

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "base/threading/thread_restrictions.h"
#include "brave/components/constants/brave_paths.h"
#include "build/build_config.h"
#include "chrome/common/chrome_paths.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace tor::test {

void DownloadTorComponent(const std::string& component_id) {
  base::ScopedAllowBlockingForTesting allow_blocking;

  const base::FilePath test_data_dir =
      base::PathService::CheckedGet(brave::DIR_TEST_DATA);

#if BUILDFLAG(IS_WIN)
  const char platform[] = "win";
#elif BUILDFLAG(IS_MAC)
  const char platform[] = "mac";
#elif BUILDFLAG(IS_LINUX)
  const char platform[] = "linux";
#endif

  const auto component_dir = test_data_dir.AppendASCII("tor")
                                 .AppendASCII("components")
                                 .AppendASCII(platform)
                                 .AppendASCII(component_id);
  ASSERT_TRUE(base::PathExists(component_dir)) << component_dir;

  const base::FilePath user_data_dir =
      base::PathService::CheckedGet(chrome::DIR_USER_DATA);

  ASSERT_TRUE(base::CopyDirectory(
      component_dir, user_data_dir.AppendASCII(component_id), true));
}

}  // namespace tor::test
