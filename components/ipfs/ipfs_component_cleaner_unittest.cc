// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ipfs/ipfs_component_cleaner.h"

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/task_environment.h"
#include "brave/components/ipfs/ipfs_common.h"
#include "testing/gtest/include/gtest/gtest.h"

TEST(IpfsComponentCleanerUnitTest, CleanIpfsComponent) {
  base::ScopedTempDir user_data_dir;
  ASSERT_TRUE(user_data_dir.CreateUniqueTempDir());
  base::test::TaskEnvironment task_environment;

  const auto cache_subdir =
      user_data_dir.GetPath().AppendASCII("brave_ipfs").AppendASCII("subdir1");
  ASSERT_TRUE(base::CreateDirectory(cache_subdir));
  const auto cache_file = cache_subdir.AppendASCII("The file 01.txt");
  ASSERT_TRUE(base::WriteFile(cache_file, "12345678901234567890"));

  const auto component_dir =
      user_data_dir.GetPath().Append(kIpfsClientComponentId);
  const auto component_subdir = component_dir.AppendASCII("subdir1");
  ASSERT_TRUE(base::CreateDirectory(component_subdir));
  ASSERT_TRUE(base::WriteFile(component_subdir.AppendASCII("The file 01.txt"),
                              "12345678901234567890"));

  ipfs::CleanupIpfsComponent(user_data_dir.GetPath());
  base::ThreadPoolInstance::Get()->FlushForTesting();
  EXPECT_TRUE(base::PathExists(cache_file));
  EXPECT_FALSE(base::PathExists(component_dir));
}
